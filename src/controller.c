#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "station.h"

#define PORT_STRLEN 6
#define DEFAULT_PORTNUM 1024
#define MIN_PORTNUM 1024
#define MAX_PORTNUM 65535

/** Struct that contains information associated with each station node. */
typedef struct station_node_info {
  int id;    /* Station identifier */
  int port;  /* Port num associated with this station's listening socket */
  pid_t pid; /* PID of the child process for this station. */
} node_info_t;

/** Struct that contains parameters for the controller node and ATC network as
 *  a whole. */
typedef struct controller_params_t {
  int listenfd;               /* file descriptor of the controller listening socket */
  int portnum;                /* port number used to connect to the controller */
  int num_stations;           /* number of stations to create */
  int *platform_counts;       /* array containing the number of platforms in each station */
  node_info_t *station_nodes; /* array of info associated with each station */
} controller_params_t;

controller_params_t ATC_INFO;

static void *controller_client_worker(void *vargp) {
  int connfd = *(int *)vargp;
  free(vargp);
  pthread_detach(pthread_self());

  rio_t rio_in;
  char line[MAXLINE];
  rio_readinitb(&rio_in, connfd);

  for (;;) {
    ssize_t n = rio_readlineb(&rio_in, line, MAXLINE);
    if (n <= 0) break; /* client closed or read err */

    /* trim newlines */
    while (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
    if (n == 0) continue; /* skip empty */

    long a1=0,a2=0,a3=0,a4=0,a5=0;

    /* SCHEDULE s train earliest duration fuel */
    if (sscanf(line, "SCHEDULE %ld %ld %ld %ld %ld", &a1,&a2,&a3,&a4,&a5) == 5) {
      int station  = (int)a1;
      int earliest = (int)a3;
      int duration = (int)a4;
      int fuel     = (int)a5;

      if (station < 0 || station >= ATC_INFO.num_stations) {
        dprintf(connfd, "Error: Station %d does not exist\n", station);
        continue;
      }
      if (earliest < 0 || earliest >= NUM_TIME_SLOTS) {
        dprintf(connfd, "Error: Invalid 'earliest' time (%d)\n", earliest);
        continue;
      }
      if (duration < 0 || duration >= NUM_TIME_SLOTS || (earliest + duration) >= NUM_TIME_SLOTS) {
        dprintf(connfd, "Error: Invalid 'duration' value (%d)\n", duration);
        continue;
      }
      if (fuel < 0) fuel = 0;

      char portstr[PORT_STRLEN];
      snprintf(portstr, sizeof(portstr), "%d", ATC_INFO.station_nodes[station].port);
      int sfd = open_clientfd((char*)"127.0.0.1", portstr);
      if (sfd < 0) { dprintf(connfd, "Error: Station %d does not exist\n", station); continue; }

      rio_writen(sfd, line, strlen(line));
      rio_writen(sfd, "\n", 1);

      rio_t rio_s; rio_readinitb(&rio_s, sfd);
      char buf[MAXLINE]; ssize_t rn;
      while ((rn = rio_readlineb(&rio_s, buf, sizeof(buf))) > 0) {
        rio_writen(connfd, buf, (size_t)rn);
      }
      close(sfd);
      continue;
    }

    /* TRAIN_STATUS s train */
    if (sscanf(line, "TRAIN_STATUS %ld %ld", &a1,&a2) == 2) {
      int station = (int)a1;
      if (station < 0 || station >= ATC_INFO.num_stations) {
        dprintf(connfd, "Error: Station %d does not exist\n", station);
        continue;
      }
      char portstr[PORT_STRLEN];
      snprintf(portstr, sizeof(portstr), "%d", ATC_INFO.station_nodes[station].port);
      int sfd = open_clientfd((char*)"127.0.0.1", portstr);
      if (sfd < 0) { dprintf(connfd, "Error: Station %d does not exist\n", station); continue; }

      rio_writen(sfd, line, strlen(line));
      rio_writen(sfd, "\n", 1);

      rio_t rio_s; rio_readinitb(&rio_s, sfd);
      char buf[MAXLINE]; ssize_t rn;
      while ((rn = rio_readlineb(&rio_s, buf, sizeof(buf))) > 0) {
        rio_writen(connfd, buf, (size_t)rn);
      }
      close(sfd);
      continue;
    }

    /* TIME_STATUS s platform start duration */
    if (sscanf(line, "TIME_STATUS %ld %ld %ld %ld", &a1,&a2,&a3,&a4) == 4) {
      int station  = (int)a1;
      int platform = (int)a2;
      int start    = (int)a3;
      int duration = (int)a4;

      if (station < 0 || station >= ATC_INFO.num_stations) {
        dprintf(connfd, "Error: Station %d does not exist\n", station);
        continue;
      }
      if (platform < 0 || platform >= ATC_INFO.platform_counts[station]) {
        dprintf(connfd, "Error: Invalid 'platform' value (%d)\n", platform);
        continue;
      }
      if (start < 0 || start >= NUM_TIME_SLOTS) {
        /* TIME_STATUS uses 'start' as the third field */
        dprintf(connfd, "Error: Invalid 'start' time (%d)\n", start);
        continue;
      }
      if (duration < 0 || duration >= NUM_TIME_SLOTS || (start + duration) >= NUM_TIME_SLOTS) {
        dprintf(connfd, "Error: Invalid 'duration' value (%d)\n", duration);
        continue;
      }

      char portstr[PORT_STRLEN];
      snprintf(portstr, sizeof(portstr), "%d", ATC_INFO.station_nodes[station].port);
      int sfd = open_clientfd((char*)"127.0.0.1", portstr);
      if (sfd < 0) { dprintf(connfd, "Error: Station %d does not exist\n", station); continue; }

      rio_writen(sfd, line, strlen(line));
      rio_writen(sfd, "\n", 1);

      rio_t rio_s; rio_readinitb(&rio_s, sfd);
      char buf[MAXLINE]; ssize_t rn;
      while ((rn = rio_readlineb(&rio_s, buf, sizeof(buf))) > 0) {
        rio_writen(connfd, buf, (size_t)rn);
      }
      close(sfd);
      continue;
    }

    /* anything else is invalid */
    dprintf(connfd, "Error: Invalid request provided\n");
  }

  close(connfd);
  return NULL;
}

/** @brief The main server loop of the controller.
 *
 *  @todo  Implement this function!
 */
void controller_server_loop(void) {
  int listenfd = ATC_INFO.listenfd;
  struct sockaddr_storage clientaddr;
  socklen_t clientlen;

  for (;;) {
    clientlen = sizeof(clientaddr);
    int connfd = accept(listenfd, (SA *)&clientaddr, &clientlen);
    if (connfd < 0) {
      if (errno == EINTR) continue;
      perror("accept");
      continue;
    }

    int *fdptr = malloc(sizeof(int));
    if (!fdptr) {
      close(connfd);
      continue;
    }
    *fdptr = connfd;

    pthread_t tid;
    if (pthread_create(&tid, NULL, controller_client_worker, fdptr) != 0) {
      close(connfd);
      free(fdptr);
      continue;
    }
    /* worker detaches itself; loop back to accept next client */
  }
}

/** @brief A handler for reaping child processes (individual station nodes).
 *         It may be helpful to set a breakpoint here when trying to debug
 *         issues that cause your station nodes to crash.
 */
void sigchld_handler(int sig) {
  while (waitpid(-1, 0, WNOHANG) > 0)
    ;
  return;
}

/** You should not modify any of the functions below this point, nor should you
 *  call these functions from anywhere else in your code. These functions are
 *  used to handle the initial setup of the Automatic Train Control system.
 */

/** @brief This function spawns child processes for each station node, and
 *         opens a listening socket for the controller to use.
 */
void initialise_network(void) {
  char port_str[PORT_STRLEN];
  int num_stations = ATC_INFO.num_stations;
  int lfd, idx, port_num = ATC_INFO.portnum;
  node_info_t *node;
  pid_t pid;

  snprintf(port_str, PORT_STRLEN, "%d", port_num);
  if ((ATC_INFO.listenfd = open_listenfd(port_str)) < 0) {
    perror("[Controller] open_listenfd");
    exit(1);
  }

  for (idx = 0; idx < num_stations; idx++) {
    node = &ATC_INFO.station_nodes[idx];
    node->id = idx;
    node->port = ++port_num;
    snprintf(port_str, PORT_STRLEN, "%d", port_num);
    if ((lfd = open_listenfd(port_str)) < 0) {
      perror("open_listenfd");
      continue;
    }
    if ((pid = fork()) == 0) {
      close(ATC_INFO.listenfd);
      initialise_node(idx, ATC_INFO.platform_counts[idx], lfd);
      exit(0);
    } else if (pid < 0) {
      perror("fork");
    } else {
      node->pid = pid;
      fprintf(stderr, "[Controller] Station %d assigned port %s\n", idx, port_str);
      close(lfd);
    }
  }

  signal(SIGCHLD, sigchld_handler);
  controller_server_loop();
  exit(0);
}

/** @brief Prints usage information for the program and then exits. */
void print_usage(char *program_name) {
  printf("Usage: %s [-n N] [-p P] -- [platform count list]\n", program_name);
  printf("  -n: Number of stations to create.\n");
  printf("  -p: Port number to use for controller.\n");
  printf("  -h: Print this help message and exit.\n");
  exit(0);
}

/** @brief   Parses the platform counts provided for each station given as the final
 *           argument to the program.
 *
 *  @param list_arg argument string containing the integer list
 *  @param expected expected number of integer values to read from the list.
 *
 *
 *  @returns An allocated array of platform counts for each station, or `NULL` if
 *           there was an issue in parsing the platform counts.
 *
 *  @warning If a list of *more* than `expected` integers is given as an argument,
 *           then all integers after the nth are silently ignored.
 */
int *parse_platform_counts(char *list_arg, int expected) {
  int *arr, n = 0, idx = 0;
  char *end, *buff = list_arg;
  if (!list_arg) {
    fprintf(stderr, "Expected platform counts for %d station nodes.\n", expected);
    return NULL;
  }
  end = list_arg + strlen(list_arg);
  arr = calloc(1, sizeof(int) * (unsigned)expected);
  if (arr == NULL)
    return NULL;

  while (buff < end && idx < expected) {
    if (sscanf(buff, "%d%n%*c%n", &arr[idx++], &n, &n) != 1) {
      break;
    } else {
      buff += n;
    }
  }

  if (idx < expected) {
    fprintf(stderr, "Expected %d platform counts, got %d instead.\n", expected, idx);
    free(arr);
    arr = NULL;
  }

  return arr;
}

/** @brief Parses and validates the arguments used to create the Automatic Train
 *         Control Network. If successful, the `ATC_INFO` variable will be
 *         initialised.
 */
int parse_args(int argc, char *argv[]) {
  int c, ret = 0, *platform_counts = NULL;
  int atc_portnum = DEFAULT_PORTNUM;
  int num_stations = 0;
  int max_portnum = MAX_PORTNUM;

  while ((c = getopt(argc, argv, "n:p:h")) != -1) {
    switch (c) {
    case 'n':
      sscanf(optarg, "%d", &num_stations);
      max_portnum -= num_stations;
      break;
    case 'p':
      sscanf(optarg, "%d", &atc_portnum);
      break;
    case 'h':
      print_usage(argv[0]);
      break;
    case '?':
      fprintf(stderr, "Unknown Option provided: %c\n", optopt);
      ret = -1;
    default:
      break;
    }
  }

  if (num_stations <= 0) {
    fprintf(stderr, "-n must be greater than 0.\n");
    ret = -1;
  }
  if (atc_portnum < MIN_PORTNUM || atc_portnum >= max_portnum) {
    fprintf(stderr, "-p must be between %d-%d.\n", MIN_PORTNUM, max_portnum);
    ret = -1;
  }

  if (ret >= 0) {
    if ((platform_counts = parse_platform_counts(argv[optind], num_stations)) == NULL)
      return -1;
    ATC_INFO.num_stations = num_stations;
    ATC_INFO.platform_counts = platform_counts;
    ATC_INFO.portnum = atc_portnum;
    ATC_INFO.station_nodes = calloc((unsigned)num_stations, sizeof(node_info_t));
  }

  return ret;
}

int main(int argc, char *argv[]) {
  if (parse_args(argc, argv) < 0)
    return 1;
  initialise_network();
  controller_server_loop();
  return 0;
}

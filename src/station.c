#include "station.h"
#include <pthread.h>

/** This is the main file in which you should implement the station server code.
 *  There are many functions here which are pre-written for you. You should read
 *  the comments in the corresponding `station.h` header file to understand what
 *  each function does, the arguments they accept and how they are intended to
 *  be used.
 *
 *  You are encouraged to implement your own helper functions to handle requests
 *  in station in this file. You are also permitted to modify the
 *  functions you have been given if needed.
 */

/* This will be set by the `initialise_node` function. */
static int STATION_ID = -1;

/* This will be set by the `initialise_node` function. */
static station_t *STATION_DATA = NULL;

platform_t *get_platform_by_idx(int platform_idx) {
  if ((platform_idx) < 0 || (platform_idx > STATION_DATA->num_platforms))
    return NULL;
  else
    return &STATION_DATA->platforms[platform_idx];
}

time_slot_t *get_time_slot_by_idx(platform_t *platform, int slot_idx) {
  if ((slot_idx < 0) || (slot_idx >= NUM_TIME_SLOTS))
    return NULL;
  else
    return &platform->time_slots[slot_idx];
}

int check_time_slots_free(platform_t *platform, int start_idx, int end_idx) {
  time_slot_t *ts;
  int idx;
  for (idx = start_idx; idx <= end_idx; idx++) {
    ts = get_time_slot_by_idx(platform, idx);
    if (ts->status == 1)
      return 0;
  }
  return 1;
}

int set_time_slot(time_slot_t *ts, int train_id, int start_idx, int end_idx) {
  if (ts->status == 1)
    return -1;
  ts->status = 1; /* Set to be occupied */
  ts->train_id = train_id;
  ts->start_time = start_idx;
  ts->end_time = end_idx;
  return 0;
}

int add_train_to_slots(platform_t *station, int train_id, int start, int count) {
  int ret = 0, end = start + count;
  time_slot_t *ts = NULL;
  for (int idx = start; idx <= end; idx++) {
    ts = get_time_slot_by_idx(station, idx);
    ret = set_time_slot(ts, train_id, start, end);
    if (ret < 0) break;
  }
  return ret;
}

int search_platform(platform_t *station, int train_id) {
  int idx, next_idx;
  time_slot_t *ts = NULL;
  for (idx = 0; idx < NUM_TIME_SLOTS; idx = next_idx) {
    ts = get_time_slot_by_idx(station, idx);
    if (ts->status == 0) {
      next_idx = idx + 1;
    } else if (ts->train_id == train_id) {
      return idx;
    } else {
      next_idx = ts->end_time + 1;
    }
  }
  return -1;
}

time_info_t lookup_train_in_station(int train_id) {
  time_info_t result = {-1, -1, -1};
  int platform_idx, slot_idx;
  platform_t *platform;
  for (platform_idx = 0; platform_idx < STATION_DATA->num_platforms; platform_idx++) {
    platform = get_platform_by_idx(platform_idx);
    if ((slot_idx = search_platform(platform, train_id)) >= 0) {
      result.start_time = slot_idx;
      result.platform_number = platform_idx;
      result.end_time = get_time_slot_by_idx(platform, slot_idx)->end_time;
      break;
    }
  }
  return result;
}

int assign_to_platform(platform_t *station, int train_id, int start, int duration, int fuel) {
  int idx, end = start + duration;
  for (idx = start; idx <= (start + fuel) && (end < NUM_TIME_SLOTS); idx++) {
    int start_slot = idx >= MIN_GAP_BETWEEN_TRAINS ? idx - MIN_GAP_BETWEEN_TRAINS : idx;                // you dont need a gap at the start of the day
    int end_slot = end >= NUM_TIME_SLOTS - MIN_GAP_BETWEEN_TRAINS ? end : end + MIN_GAP_BETWEEN_TRAINS; // you dont need a gap at the end of the day
    if (check_time_slots_free(station, start_slot, end_slot)) {
      add_train_to_slots(station, train_id, idx, duration);
      return idx;
    }
    end++;
  }
  return -1;
}

time_info_t schedule_train(int train_id, int start, int duration, int fuel) {
  time_info_t result = {-1, -1, -1};
  platform_t *platform;
  int platform_idx, slot;
  for (platform_idx = 0; platform_idx < STATION_DATA->num_platforms; platform_idx++) {
    platform = get_platform_by_idx(platform_idx);
    if ((slot = assign_to_platform(platform, train_id, start, duration, fuel)) >= 0) {
      result.start_time = slot;
      result.platform_number = platform_idx;
      result.end_time = slot + duration;
      break;
    }
  }
  return result;
}

station_t *create_station(int num_platforms) {
  station_t *data = NULL;
  size_t memsize = 0;
  if (num_platforms > 0) {
    memsize = sizeof(station_t) + (sizeof(platform_t) * (unsigned)num_platforms);
    data = calloc(1, memsize);
  }
  if (data)
    data->num_platforms = num_platforms;
  return data;
}

void initialise_node(int station_id, int num_platforms, int listenfd) {
  STATION_ID = station_id;
  STATION_DATA = create_station(num_platforms);
  if (STATION_DATA == NULL)
    exit(1);
  station_node_loop(listenfd);
}

/* coarse-grained station lock */
static pthread_mutex_t station_lock = PTHREAD_MUTEX_INITIALIZER;

#define ST_LOCK()   pthread_mutex_lock(&station_lock)
#define ST_UNLOCK() pthread_mutex_unlock(&station_lock)

/* thread routine for each client */
static void *station_client_worker(void *vargp) {
    int connfd = *(int *)vargp;
    free(vargp);
    pthread_detach(pthread_self());

    rio_t rio;
    char line[MAXLINE];
    ssize_t n;

    rio_readinitb(&rio, connfd);
    n = rio_readlineb(&rio, line, sizeof(line));
    if (n <= 0) {
        close(connfd);
        return NULL;
    }
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
    if (n == 0) {
        close(connfd);
        return NULL;
    }

    long a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0;
    int handled = 0;

    /* SCHEDULE */
    if (sscanf(line, "SCHEDULE %ld %ld %ld %ld %ld", &a1, &a2, &a3, &a4, &a5) == 5) {
        ST_LOCK();
        time_info_t ti = schedule_train((int)a2, (int)a3, (int)a4, (int)a5);
        if (ti.platform_number >= 0) {
            char tstart[6], tend[6];
            int sh = IDX_TO_HOUR(ti.start_time), sm = IDX_TO_MINS(ti.start_time);
            int eh = IDX_TO_HOUR(ti.end_time + 1), em = IDX_TO_MINS(ti.end_time + 1);
            snprintf(tstart, sizeof(tstart), "%02d:%02d", sh, sm);
            snprintf(tend, sizeof(tend), "%02d:%02d", eh, em);
            dprintf(connfd, "SCHEDULED %d at PLATFORM %d: %s-%s\n",
                    (int)a2, ti.platform_number, tstart, tend);
        } else {
            dprintf(connfd, "Error: Cannot schedule %d\n", (int)a2);
        }
        ST_UNLOCK();
        handled = 1;
    }

    /* TRAIN_STATUS */
    if (!handled && sscanf(line, "TRAIN_STATUS %ld %ld", &a1, &a2) == 2) {
        ST_LOCK();
        time_info_t ti = lookup_train_in_station((int)a2);
        if (ti.platform_number >= 0) {
            char tstart[6], tend[6];
            int sh = IDX_TO_HOUR(ti.start_time), sm = IDX_TO_MINS(ti.start_time);
            int eh = IDX_TO_HOUR(ti.end_time + 1), em = IDX_TO_MINS(ti.end_time + 1);
            snprintf(tstart, sizeof(tstart), "%02d:%02d", sh, sm);
            snprintf(tend, sizeof(tend), "%02d:%02d", eh, em);
            dprintf(connfd, "TRAIN %d scheduled at PLATFORM %d: %s-%s\n",
                    (int)a2, ti.platform_number, tstart, tend);
        } else {
            dprintf(connfd, "TRAIN %d not scheduled at station %d\n", (int)a2, STATION_ID);
        }
        ST_UNLOCK();
        handled = 1;
    }

    /* TIME_STATUS */
    if (!handled && sscanf(line, "TIME_STATUS %ld %ld %ld %ld", &a1, &a2, &a3, &a4) == 4) {
        ST_LOCK();
        platform_t *pf = get_platform_by_idx((int)a2);
        if (!pf) {
            dprintf(connfd, "Error: Invalid 'platform' value (%d)\n", (int)a2);
        } else {
            int end = (int)a3 + (int)a4;
            for (int idx = (int)a3; idx <= end; idx++) {
                char t[6];
                int hh = IDX_TO_HOUR(idx), mm = IDX_TO_MINS(idx);
                snprintf(t, sizeof(t), "%02d:%02d", hh, mm);
                time_slot_t *ts = get_time_slot_by_idx(pf, idx);
                int occ = ts->status;
                int tid = occ ? ts->train_id : 0;
                dprintf(connfd, "STATION %d PLATFORM %d %s: %c - %d\n",
                        STATION_ID, (int)a2, t, occ ? 'A' : 'F', tid);
            }
        }
        ST_UNLOCK();
        handled = 1;
    }

    if (!handled) {
        dprintf(connfd, "Error: Invalid request provided\n");
    }

    close(connfd);
    return NULL;
}

void station_node_loop(int listenfd) {
    for (;;) {
        struct sockaddr_storage clientaddr;
        socklen_t clientlen = sizeof(clientaddr);
        int connfd = accept(listenfd, (SA *)&clientaddr, &clientlen);
        if (connfd < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            continue;
        }

        int *fdp = malloc(sizeof(int));
        if (!fdp) {
            close(connfd);
            continue;
        }
        *fdp = connfd;

        pthread_t tid;
        if (pthread_create(&tid, NULL, station_client_worker, fdp) != 0) {
            close(connfd);
            free(fdp);
            continue;
        }
        /* worker detaches itself, loop continues */
    }
}

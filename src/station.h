#ifndef STATION_HEADER
#define STATION_HEADER

#include "network_utils.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ENABLE_LOG
#define LOG(...)                                     \
  do {                                               \
    fprintf(stderr, "[" __FILE__ ":%d] ", __LINE__); \
    fprintf(stderr, __VA_ARGS__);                    \
  } while (0)

#else
#define LOG(...)
#endif

/* Each platform's schedules is broken up into 96 slots 15 minutes long. */
#define NUM_TIME_SLOTS 96

/* Minimum number of time slots required between consecutive train allocations */
#define MIN_GAP_BETWEEN_TRAINS 1  // Can be adjusted (1 = 15 minutes)

/** Macros to convert an index value to hour/minutes. **/
#define IDX_TO_HOUR(idx) (((idx) >> 2) % 24)
#define IDX_TO_MINS(idx) (((idx) % 4) * 15)

/** Struct Definitions for train stations and their schedules. **/
typedef struct station_t station_t;

struct time_slot_t {
  /* If the `status` is 1, this time slot has a train assigned to this station. */
  int status;
  /* ID of train occupying this slot. Should be 0 if this slot is free. */
  int train_id;
  /* When occupied, this is the index of the time slot in which the train first
   * landed at this station. */
  int start_time;
  /* When occupied, this is the index of the time slot in which the train will
   * leave this station. */
  int end_time;
};

typedef struct time_slot_t time_slot_t;

/** This `station_t` structure is currently just a wrapper for an array of time
 *  slots. We define it like this to make it easy to include any necessary extra
 *  information when implementing multithreading. */
struct platform_t {
  time_slot_t time_slots[NUM_TIME_SLOTS];
};

typedef struct platform_t platform_t;

/** Each station has a number of platforms, and an array of those platform schedules.
 *  @note: This structure definition uses a "flexible array member" to represent
 *         the variable number of platforms.
 */
struct station_t {
  int num_platforms;  // Number of platforms in this station
  platform_t platforms[]; // Array of each platform.
};

/** This structure is used to represent a (station index, start time, end time)
 *  triple. This is used as a return value for functions
 */
typedef struct time_info_t time_info_t;

struct time_info_t {
  int platform_number;
  int start_time;
  int end_time;
};

/** Helper functions and macros defined for you to use. */

/** @brief Allocates sufficient memory for an station struct containing all
 *         information needed in an individual station node.
 *
 *  @param num_platforms the number of platforms to create in this station node.
 *
 *  @returns A pointer to an `station_t` structure.
 *
 *  @note Certain extension tasks (such as introducing multithreading) may
 *  require you to modify this function.
 */
station_t *create_station(int num_platforms);

/** @brief This function is called after forking a child process to instantiate
 *         and run an individual station node.
 *
 *  @param station_id The identifier of this station.
 *  @param num_platforms  The number of platforms associated with this station
 *  @param listenfd   The listening socket this station will use to accept
 *                    connections from the controller.
 *
 *  @note If any step of the initialisation fails, the subprocess of the station
 *        node will exit with return code 1.
 */
void initialise_node(int station_id, int num_platforms, int listenfd);

/** The following functions all require the station to be instantiated  */

/** @brief Returns a pointer to the `station_idx`th station schedule of the "global"
 *         station struct. Returns `NULL` if `station_idx` out of range.
 */
platform_t *get_platform_by_idx(int platform_idx);

/** @brief Returns a pointer to the `slot_idx`th time slot in a platform. If the
 *         given `slot_idx` is out of range, returns NULL.
 */
time_slot_t *get_time_slot_by_idx(platform_t *platform, int slot_idx);

/** @brief  Checks whether the time slots of a given platform in the range
 *          `[start_idx]..[end_idx]` (inclusive) are all currently unoccupied.
 *
 *  @return 1 if ALL slots are unoccupied, 0 if not.
 */
int check_time_slots_free(platform_t *platform, int start_idx, int end_idx);

/** @brief Instantiates the members of the time slot pointed to by `ts` based
 *         on the `train_number`, `start_idx` and `end_idx` arguments. If the time
 *         slot is already marked as occupied, this function returns `-1` and
 *         the values in the time slot are not modified.
 */
int set_time_slot(time_slot_t *ts, int train_number, int start_idx, int end_idx);

/** @brief   Marks the time slots `[start]..[start_count]` (inclusive) of the
 *           given `station` as occupied by a train.
 *
 *  @returns `0` if all time slots successfully set, `-1` if there was an issue
 *           assigning any of the time slots.
 *
 *  @warning In the case of a "partial success" where assigning the first `n`
 *           slots was successful, but the `n+1`th was already occupied, this
 *           function will return -1 to indicate an error, but any successfully
 *           updated time slots will remain modified. It is a good idea to call
 *           `check_time_slots_free` prior to calling this function.
 */
int add_train_to_slots(platform_t *platform, int train_number, int start, int count);

/** @brief   Searches the given `platform` for a time slot assigned to `train_number`.
 *
 *  @returns The index in the platform schedule at which the given `train_number` first
 *           appears, or -1 if the train is not scheduled in this platform.
 */
int search_platform(platform_t *platform, int train_number);

/** @brief   Searches through each platform of the station for information about
 *           when a train given by `train_number` is
 *
 *  @returns A `time_info_t` structure that contains the platform number and start
 *           time for a given train number. If the train_number is not found anywhere in
 *           this station, then each value in the struct will be set to `-1`.
 * */
time_info_t lookup_train_in_station(int train_number);

/** @brief   Attempt to assign the given train in this `platform`, based on it's
 *           required parameters (earliest landing time, duration of time to
 *           remain in the platform, remaining fuel).
 *
 *           If this function returns an index >= 0, this means the schedule was
 *           updated so that each time slot in range `[start]..[start+duration]`
 *           (inclusive) was updated to contain this train information.
 *
 *  @param station     Pointer to the station that the train is added to.
 *  @param train_id Train identifier
 *  @param start    Earliest time slot index this train can be placed in
 *  @param duration Number of time slots this train will remain in the station for
 *  @param fuel     Indicator for the remaining fuel this train has.
 *
 *  @note    There are certain guarantees this function makes for the
 *           relationship between the assigned start time and the given
 *           parameters:
 *
 *           - `assigned >= start`
 *
 *           - `assigned + duration < NUM_TIME_SLOTS`
 *
 *           - `assigned + start <= fuel`
 *
 *  @returns The starting time index this train was assigned to, or -1 if the
 *           train could not be assigned any slot in this station.
 */
int assign_to_platform(platform_t *station, int train_number, int start, int duration, int fuel);
  
/** @brief  A function to attempt to schedule a train in this station, based on
 *          the required parameters.
 *
 *          This function will call `assign_to_platform` for each station in the station,
 *          and set the values of the returned `time_info_t` structure to the
 *          station number and assigned starting time if successful.
 */
time_info_t schedule_train(int train_number, int start, int duration, int fuel);

/** @brief The main server loop for an individual station node.
 *
 *  @todo  Implement this function!
 *
 *  @param listenfd This is the file descriptor of the listening socket for the
 *         station node to use when awaiting connections from the main controller
 *         node.
 */
void station_node_loop(int listenfd);

#endif
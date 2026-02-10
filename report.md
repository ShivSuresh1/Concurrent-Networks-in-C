# Report

## Overview
My train traffic control network is designed around a single Controller Node and multiple Station Nodes that communicate through TCP sockets. The controller serves as the central coordinator. It recieves requests from clients, determines which station should process each one, forwards the request to that station and then relays the response back to the client. Each station is responssible for managing it's own platforms and timetable, handling local scheduling tasks and responding to train status queries within its area.

When the system starts up, the controller reads command line arguments that tell it how many stations and platforms to create. It then sets up a network listener for each Station. When a client connects, the controller reads the request, figures out which Station ID it belongs to, and opens a socket connection to that station process. It sends the request across tgeb waits for the response, and finally sends the result back to the client before closing the connection. This desing keeps the global coordination handled by the controller separate from the local scheduling handled by the stations.

The controller was later improved to be concurrent by using a multithreaded server loop. Every client connection is handled by its own worker thread running in detached mode. This allowas for for several clients to communicate with the controller at the one time. It also shows showing that the system supports full concurrency right from the main entry point.

Each station node was also made concurrent. starting one thread for every connection, a single coarse grained mutex called station_lock is used to protect all the timetable data. This ensures that even when many clients are reading or updating the stations data at once, everything stays safe and consistent. This simple-locking setup meets the dsistinction level criteria.

## Request format
The request formed I used is a simple, text-line protocol between nodes. each client -> controller request is a single ascii line terminated by \n, with a fixed command keyword followed by space-seperated fields
```
SCHEDULE <station> <train> <earliest> <duration> <fuel>

TRAIN_STATUS <station> <train>

TIME_STATUS <station> <platform> <start> <duration>
```

The controller parses and sanity checks the line, then opens a short-lived tcp connection to the target station and forwards the exact same line verbatim (newline included). Each controller -> station exchange is strictly one request per connection. The station reads a single line, processes it, writes back either a single line response or a small multi-line block (for TIME_STATUS), then closes. The controller streams those bytes back to the original client connection and keeps that client socket open for additional lines. This preserves a clean boundary sughc that there can be many requests per client connection, but exactly one per controller-station hop.

### Why this format: 
I choose this format becauise it’s easy to reason about and very debugable. Bcause the controller forwards the original text unchanged, there’s no risk of reserialisation bugs between layers, and error strings stay consistant across nodes. Using one request per controller / station connection also simplifies lifecycles. Resource cleanup is deterministic, there’s no half-framed messages, and station workers don’t carry state between clients. That made adding coarse locks at the station straightforward, since each worker’s critical section is small and clearly scoped.

### Efficiency 
There is a small overhead from creating a fresh loopback connection per forwarded request, but on localhost this cost is tiny compared to the clarity we gain. The protocol stays compact avoidinmg length prefixing or binary framing and keeps cpu time in parsing to near zero. Overall the approach is optimised for debugability first with good enough efficiency.
 
## Extensions
### Multithreading - Controller Node 
For the controller node I implemented a multithreaded server that runs each client connection inside its own worker thread. Every time a new client connects, the controller accepts the connection and assigns it to a worker, which manages that client independently. inside each worker, the system reads the clients request line identifies which station it should be sent to, opens a small TCP connection to that station, forwards the message exactly as it was received, waits for the station’s reply and finally sends the response back to the client. When the client disconnects the worker closes the connection and ends cleanly.

This design gives full concurrency at the controller level. Multiple clients can communicate with the controller at the same time without blocking one another. Each worker runs detached so resources are released automatically once the client session finishes. The controller itself doesn’t share any mutable data after startup; its configuration and list of station ports are read-only, so there is no need for any synchronisation mechanisms like locks or semaphores. This keeps the code simple, safe and easy to reason about.

The main advantage of this approach is that it makes the system responsive and simple to debug. Because each client’s messages are handled within a single thread, all the logs from that client appear in order and are easy to trace. Performance wise, it scales well. The controller can handle many concurrent clients without a noticable increase in latency, since most of the work involves network i/o rather than cpu processing.

Overall, this multithreaded controller design achieves eficient concurency while staying reliable and maintainable. It shows the intended extension for concurrent request handling, balancing performance wth clarity and debuggability.

### Multithreading - Station Node 
Each station node was improved to serve multiple clients at the same time using a multithreaded setup. the station’s main loop keeps listening for new connections, and when a client connects it quickly accepts the connection and assigns it to a worker thread. The worker is detached which means it handles its own lifetime and cleans up automatically when done. Inside the worker, the station reads one request line from the client, processes the command, sends the response back, then closes the socket. This setup keeps one request per connection which makes the system predictable and easier to manage.

The station supports three main commands: SCHEDULE, TRAIN_STATUS, and TIME_STATUS. Each type of request has a slightly different job but the general approach stays the same. SCHEDULE looks for free time slots and reserves one for the train. TRAIN_STATUS checks and returns an existing record. TIME_STATUS shows how busy a platform is across a range of times. Having one thread per request means that many clients can check or book trains at the same time without stopping each other.

To keep everything correct I used a simple locking system inside each station. All timetable data is shared, so it needs to be protected when several threads access it. I added one mutex per station called station_lock, which protects all timetable reading and writing. When a worker needs to look at or update the schedule, it locks station_lock, does its work, then unlocks it before sending the reply.

The locking rules are simp[l]e:

 - SCHEDULE -> the lock is acquired before searching for gaps and booking slots.
 - TRAIN_STATUS -> the lock is acquired while reading the train record.
 - TIME_STATUS -> the lock is held while iterating over the requested window to make sure the report is consistent.

Each time slot is either free or taken by one train, and no half-finished changes can ever be seen. Even though using a coarse locking method can slightly limit parallel work (for example, when two clients contact the same station together), it keeps the design simple and dependable. Different stations still work at the same time, so the full network stays very concurrent.

Deadlocks are prevented because there is only one mutex for each station and no nested locks. Every worker thread follows the same pattern: read the request, get the lock, do the read or write, release the lock, then send the reply. There are no links or waiting chains between stations, so the system cannot freeze. Most of the request reading and network communication happens outside the locked section whenever possible to keep locking short and make the system more responsive.

## Testing

To test my program, I used both the provided tests and my own manual concurrency testing. I started by checking that all provided tests passed once the single-threaded version was complete. After that was steady, I slowly added concurrency to both the controller and the station nodes, running the same tests again at every stage. This helped me make sure that no new errors or timing issues appeared and that the output of the concurrent version still matched the single-threaded version correctly

Then I moved to concurrency tests using  terminal windows and nc clients to act like many users connecting at the same time. These tests were meant to make sure that the concurrent system behaved correctly and that all stations handled multiple requests smoothly without interfering with each other. I did this asd follows:

### Controller concurrency testing
After launching the controller and connecting 2 terminals, I ran:
```
while true; do printf "TIME_STATUS 0 0 0 95\n"; sleep 0.4; done | nc 127.0.0.1 4000
```
in terminal A. This kept one client constantly sending long-running TIME_STATUS requests. In Terminal B, while A was still running, I connected again and sent shorter queries like:
```
TRAIN_STATUS 0 1001
SCHEDULE 1 2500 10 2 0
TRAIN_STATUS 1 2500
```
Even though Terminal A was constantly streaming data, Terminal B received instant responses. This proved that the controller node was fully concurrent.

### Station concurrency testinfg
Similarly, after launching the station and connecting 2 terminals, I ran:
```
while true; do printf "TIME_STATUS 0 0 0 95\n"; sleep 0.2; done | nc 127.0.0.1 4001
```
in terminal A. Then i sejnt: 
```
SCHEDULE 0 7777 10 3 0
TRAIN_STATUS 0 7777
```
to terminal B.

While terminal A consistently published long reports, terminal Bs commands still completed successfully. This proves that the station thread pool handled multiple clients correctly and that the coarse rained station_lock prevented corruption 9without freezing the node).

In terms of troubles while testing: during  testing I encountered mixed outputs from two concurrent TIME_STATUS requests. This revealed a race condition inside the shared timetable data. I fixed this by adding the coarse station_lock mutex.This serialised access to shared memory and fixed the issue.

After these tests, all logs showed consistant ordering, no deadlocks occurred, and resource usage stayed stable

Also in testing, I noticed that sometimes the output from two TIME_STATUS requests came out all jumbled. Some lines that were meant to stay marked as free  changed to allocated or swapped back halfway through the list. It didn’t make sense, since no new schedule had been added. After a bit of digging, I realised that this was happening because two threads were using the same timetable at the same time. One was reading the data to print it while another was updating it. Because the TIME_STATUS command prints one line at a time, the data could change partway through, which made the report a mix of old and new info. To fix this, I added a station_lock mutex around all reads and writes to the timetable. This meant that only one thread could look at or edit the schedule at a time. After hte change, every TIME_STATUS request showed a clean, stable snapshot of the timetable. The issue was fixed
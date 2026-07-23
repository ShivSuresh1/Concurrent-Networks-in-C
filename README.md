# Train Traffic Control Network – Skills Overview

This project implements a networked **train traffic control system** written in C, using sockets and multithreading to coordinate a controller node with multiple station nodes. The goal was to design a correct, concurrent networked system while maintaining predictable behavour and clean outputs. This project was developed as a part of COMP2310 Systems, Networks, and Concurrency at the Australian National University.

## Core Skills Demonstrated

### Network Programming (C, TCP Sockets)
- Built a client server architecture using **TCP sockets** on localhost.
- Implemented a central controller that accepts multiple client connections and forwards requests to station nodes.
- Designed a simple, text-based request protocol that is easy to debug using tools like `nc`.
- Managed socket lifecycles carefully, ensuring all connections are closed correctly to avoid leaks.

### Concurrency and Multithreading
- Implemented **concurrent servers** using POSIX threads (`pthreads`).
- Enabled the controller node to handle multiple clients at the same time without blocking.
- Enabled station nodes to process multiple incoming requests concurrently.
- Used detached worker threads so resources are cleaned up automatically.

### Synchronisation and Locking
- Identified shared mutable state inside station timetable data.
- Designed and implemented a **coarse-grained locking scheme** using mutexes to protect shared schedules.
- Prevented race conditions between concurrent reads (`TIME_STATUS`) and writes (`SCHEDULE`).
- Avoided deadlocks by using a single mutex per station and a strict lock-unlock order.

### Systems Design and Debugging
- Structured the system so responsibilities are clearly seperated between controller and stations.
- Preserved identical output behavour between sequential and concurrent versions.
- Debugged nondeterministic race conditions caused by concurrent access to shared memory.
- Used incremental testing to verify correctness at each stage of development.

### Testing and Validation
- Verified correctness using provided automated tests.
- Performed manual stress testing with multiple concurrent clients.
- Tested real concurrency scenarios where long requests run alongside short ones.
- Confirmed system stability under high connection counts.

### Performance Trade-offs
- Balanced performance and simplicity by prioritising correctness and clarity.
- Accepted reduced parallelism within a single station in exchange for safe and predictable behavour.
- Achieved good real-world performance due to IO-bound workloads and parallel station execution.

## Tools and Technologies
- **Language:** C  
- **Concurrency:** pthreads  
- **Networking:** BSD sockets (TCP)  
- **Build System:** Make  
- **Debugging:** logging, manual socket testing (`nc`)  

## Summary

This project demonstrates practical systems programming skills, including low-level networking, multithreading, synchronisation, and debugging concurrent programs. The final system is concurrent, robust, and easy to reason about, making it suitable for real-world style networked applications where correctness is critical.

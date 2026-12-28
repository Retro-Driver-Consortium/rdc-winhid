# NT Setup file port host checks

The file port and its host fixture compiled with the MSVC 6.0 headers
and /W3 /WX /O1 /Gs999999. The fixture exited successfully. It checked
relative names, reserved devices, queue pair parsing, foreign and
duplicate entries, backup token equality, metadata and data changes,
and 8.3 token name encoding. The port object's 31 static Win32 imports
were present in the NT 3.1 floor lists.

The fixture exercised only in-memory logic. Filesystem durability,
access to loaded images, security descriptor round trips, and Session
Manager consumption of deferred operations require OS and filesystem
qualification.


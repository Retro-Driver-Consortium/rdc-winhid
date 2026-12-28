# S5 native x86 catalogs

The setup host runner exercises the release checker with fake member
and destination trust observations. The catalog hash fixture checks
exact SHA-1 members and independently observed SHA-1 signature
acceptance on 2000 SP4, XP SP3, Server 2003 SP2, Vista SP2 and 7 SP1.
The release fixture checks all seven source INF declarations and rejects
missing catalogs, unsigned catalogs, incomplete membership, wrong bytes
and missing baseline evidence.

The first catalog hash run failed because the tree had no catalog
acceptance check. The first release run named all seven missing
CatalogFile declarations. Both fixtures passed after implementation.
Seven catalog mutants were rejected.

One Windows host run used WinDDK 7.1 Inf2Cat with all four generation
targets. The input used the seven stamped INFs and copies of a kit
driver as fixture payloads. Inf2Cat reported no errors or warnings and
produced seven unsigned catalogs. The checker found the fourteen SHA-1
members. Replacing a fixture payload caused the member check to fail.
The release check rejected the unsigned output. A separate read of a
WinDDK 7.1 content catalog verified one existing SHA-1 signature locally.

The five retail trust rows were modeled by the host fixtures.
Retail acceptance and maintainer signing remain open.

The full MSVC6 setup host runner passed with 290 PLAN checks and 15784
APPLY checks and zero failures in either. The packaging suite reported
52 passes and four skips. The names, settings, log keys and Setup source
checks passed.

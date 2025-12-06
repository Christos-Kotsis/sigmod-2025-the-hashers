Ανάπτυξη λογισμικού για πληροφοριακά συστήματα Εργασία 2
===============================================================

Authors
--------

* Κώτσης Χρήστος        ΑΜ: 1115-2022-00087     email: sdi2200087@di.uoa.gr
* Βασιλειάδης Κλέανθης  AM: 1115-2022-00017     email: sdi2200017@di.uoa.gr
* Καπέλλας Έκτορας      ΑΜ: 1115-2022-00061     email: sdi2200061@di.uoa.gr

Η εργασία υλοποιήθηκε ομαδικά με ίση συμμετοχή και συνεισφορά των μελών. 
Τα κομμάτια κώδικα που έγραψε ο καθέ ενας αντιστοιχούν στα commits του στο repo.

Compilation & Run
------------------

Για την εκτέλεση όλων των αλγορίθμων έχουμε αλλάξει συγκεκριμένα σημεία του CMakeLists.txt. Επίσης έχουμε φτιάξει δύο bash scripts για την ευκολότερη εκτέλεση των queries καθώς και για τα unit tests.

Για την εκτέλεση του προγράμματος τρέξτε τις παρακάτω εντολές στον κατάλογο k23a-2025-d1-the-hashers:

* Για τα queries: `./scripts/run_queries.sh`

* Για τα tests:

    1) unordered map: -

    2) Robin Hood Hashing: `./scripts/run_tests.sh RH`

    3) Cuckoo Hashing: `./scripts/run_tests.sh CK`

    4) Hopschotch Hashing: `./scripts/run_tests.sh HS`

    5) Unchained Hash Table: `./scripts/run_tests.sh UC`

    6) MyColumnarTable: `./scripts/run_tests.sh MC`

    7) ColumnBuilder: `./scripts/run_tests.sh CB`
Ανάπτυξη λογισμικού για πληροφοριακά συστήματα Εργασία 1
===============================================================

Authors
--------

* Κώτσης Χρήστος        ΑΜ: 1115-2022-00087     email: sdi2200087@di.uoa.gr
* Βασιλειάδης Κλέανθης  AM: 1115-2022-00017     email: sdi2200017@di.uoa.gr
* Καπέλλας Έκτορας      ΑΜ: 1115-2022-00061     email: sdi2200061@di.uoa.gr

Η εργασία υλοποιήθηκε ομαδικά με ίση συμμετοχή και συνεισφορά των μελών. 
Τα κομμάτια κώδικα που έγραψε ο καθέ ενας αντιστοιχούν στα commits του στο repo.

Οι υλοποιήσεις των hash tables που έχουμε φτιάξει, έχουν γινει με τέτοιο τρόπο ωστε να μην χρειαστεί καμία 
αλλαγή στο `execute.cpp` και κατά βάση περιέχουν τις απολύτως απαραίτητες λειτουργίες για την ενσωμάτωση τους 
στο join pipeline. 

Compilation & Run
------------------

Για την εκτέλεση όλων των αλγορίθμων έχουμε αλλάξει συγκεκριμένα σημεία του CMakeLists.txt. Επίσης έχουμε φτιάξει δύο bash scripts για την ευκολότερη εκτέλεση των queries με κάθε εναν απο τους αλγόριθμους καθώς και για τα unit tests.

Για την εκτέλεση του προγράμματος τρέξτε τις παρακάτω εντολές στον κατάλογο k23a-2025-d1-the-hashers:

1) unordered map

* Για τα queries: `./scripts/run_queries.sh BS`
* Για τα tests:  -

2) Robin Hood Hashing

* Για τα queries: `./scripts/run_queries.sh RH`
* Για τα tests:  `./scripts/run_tests.sh RH`

3) Cuckoo Hashing

* Για τα queries: `./scripts/run_queries.sh CK`
* Για τα tests:  `./scripts/run_tests.sh CK`

4) Hopschotch Hashing

* Για τα queries: `./scripts/run_queries.sh HS`
* Για τα tests:  `./scripts/run_tests.sh HS`
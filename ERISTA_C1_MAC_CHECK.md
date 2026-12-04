# C1 and T2-L: checks to run on the Mac

C1 (`diag_t4a2`) and T2-L (`diag_t2l`) are built here with `tools/package/diag_images.py`. T2-L also has a Bazel target, `//boot:diag_t2l`. C1 has no Bazel rule yet. Nothing below touches a device, the SD card or `~/t4a1-verified-97931839f`.

Run from the repository root.

1. Build both derived images beside their parents, audit all four and compare:

   ```
   python3 tools/package/derived_check.py --out ~/derived-check
   ```

   Expect four lines ending `inspection and audit passed`, three `equal` lines and exit code 0. Send the hash lines back. They are Mac clang hashes: comparable with a later Mac run, not with the Linux ones in `boot/diag/`.

2. Run the tests:

   ```
   bazel test //tools/package/test:diag_t4a2_test //tools/package/test:diag_t2l_test //tools/package/test:derived_check_test \
     //boot/diag/loader/test:allowlist_union_test //boot/diag/loader/test:t2l_test //boot/diag/loader/test:t2l_report_test
   ```

   The recorded-hash checks skip unless clang is 18.1.3; everything else runs.

3. Build the Bazel T2-L image and audit its object:

   ```
   bazel build //boot:diag_t2l
   python3 tools/package/diag_mmio_audit.py --disassembly bazel-bin/boot/diag_t2l/loader.dis \
     --uboot-image bazel-bin/boot/diag_t2l/loader.uboot.bin --t2 --t2-sources boot/diag/loader
   ```

   Expect `AUDIT PASSED (T2)`.

The limits in `//boot:diag_t2l` and `diag_images.T2L_ARGUMENTS` are placeholders for a host build. The owner's values replace them before any run is requested, and the hashes change with them.

## Result

The owner ran step 1 and the four new Bazel tests on 2026-12-04 at `69c37ca14`: all four images passed inspection and audit, `diag_t4a2` equals `diag_t4a1` and `diag_t2l` equals `diag_t2` in register accesses, and `t2l_test`, `t2l_report_test`, `diag_t2l_test` and `derived_check_test` pass. The Mac hashes are in `boot/diag/erista-derived-mac-hashes.txt`. Step 3 (`//boot:diag_t2l` object audit) was not reported.

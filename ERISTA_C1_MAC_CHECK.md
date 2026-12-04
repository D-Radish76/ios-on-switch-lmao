# C1 and T2-L: checks to run on the Mac

C1 (`diag_t4a2`) and T2-L (`diag_t2l`) are built here with `tools/package/diag_images.py`. Both also have Bazel targets, `//boot:diag_t2l` and `//boot:diag_t4a2`. Nothing below touches a device, the SD card or `~/t4a1-verified-97931839f`.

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

4. Build the C1 package and check it the way T4-A1's was:

   ```
   bazel build //boot:diag_t4a2
   python3 tools/package/diag_mmio_audit.py --disassembly bazel-bin/boot/diag_t4a2/loader.dis \
     --uboot-image bazel-bin/boot/diag_t4a2/loader.uboot.bin --t4a1
   python3 tools/package/diag_package_check.py --package bazel-bin/boot/diag_t4a2/package \
     --loader bazel-bin/boot/diag_t4a2/loader.uboot.bin --entry ios-diag-t4a2 --title "iOS Diag T4A2" --ident iDiagA2
   bazel test //tools/package/test:diag_t4a2_package_test //tools/package/test:t2l_params_test //tools/package/test:t2l_screen_test \
     //tools/package/test:wdt_wait_budget_test //tools/package/test:erista_package_test
   ```

   Expect `AUDIT PASSED (T4-A1)`, `IDENTICAL`, and the tests passing. `bootloader/ini/ios-diag-t4a2.ini`, `bl31.bin` and `script.txt` should hash as in `boot/diag/erista-t4a2-package-hashes.txt`; send back the `bl33.bin` and `loader.uboot.bin` hashes. Copy nothing to a card.

The limits in `//boot:diag_t2l` and `diag_images.T2L_ARGUMENTS` are placeholders for a host build. The owner's values replace them before any run is requested, and the hashes change with them.

## Result

The owner ran step 1 and the four new Bazel tests on 2026-12-04 at `69c37ca14`: all four images passed inspection and audit, `diag_t4a2` equals `diag_t4a1` and `diag_t2l` equals `diag_t2` in register accesses, and `t2l_test`, `t2l_report_test`, `diag_t2l_test` and `derived_check_test` pass. The Mac hashes are in `boot/diag/erista-derived-mac-hashes.txt`. Step 3 (`//boot:diag_t2l` object audit) was not reported.

Owner, 2026-12-04 at `065a9c47f`: `bazel build //boot:diag_t4a2` succeeded, `AUDIT PASSED (T4-A1)`, `diag_package_check` said `IDENTICAL`, 5 of 5 Bazel tests pass, and the three compiler-independent files match. `bl33.bin` is `6e2a6b94…ebaec7` and `loader.uboot.bin` is `14b959cf…d0ff6` (full hashes in `boot/diag/erista-t4a2-package-hashes-mac.txt`). C1 is ready for an approval request; no run has been approved.

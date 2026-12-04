"""T2-L's run parameters: the one place the limits, the run length and the time cap are written.

//boot:diag_t2l and tools/package/diag_images.py both read this file, and tools/package/t2l_params.py checks it. The values below
are candidate A of ERISTA_T2L_PREP.md, which the owner named as the candidate (2026-12-04 13:47 JST). The status stays PLACEHOLDER until the owner
sets OWNER_SET and approves a run. The image hash depends on every value.
"""

T2L_PARAMS_STATUS = "PLACEHOLDER"

T2L_PARAMS = {
    "STOP_MILLICELSIUS": 50000,
    "STALE_MS": 3000,
    "MAX_DROP_MILLICELSIUS": 15000,
    "MAX_BAD_READS": 3,
    "PASSES": 10,
    "PERIOD_US": 1000000,
    "MAX_RUNTIME_US": 20000000,
}

T2L_DEFINES = ["-DSWITCH_DIAG_T2=1", "-DSWITCH_DIAG_T2L=1"] + ["-DSWITCH_T2L_%s=%d" % (key, value) for key, value in T2L_PARAMS.items()]

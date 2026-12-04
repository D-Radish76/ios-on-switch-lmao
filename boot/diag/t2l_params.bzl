"""T2-L's run parameters: the one place the limits, the run length and the time cap are written.

//boot:diag_t2l and tools/package/diag_images.py both read this file, and tools/package/t2l_params.py checks it. The values below
are placeholders for a host build; the owner replaces them and sets the status to OWNER_SET before any run is requested
(ERISTA_T2L_PREP.md). The image hash depends on every value.
"""

T2L_PARAMS_STATUS = "PLACEHOLDER"

T2L_PARAMS = {
    "STOP_MILLICELSIUS": 60000,
    "STALE_MS": 10000,
    "MAX_DROP_MILLICELSIUS": 15000,
    "MAX_BAD_READS": 3,
    "PASSES": 10,
    "PERIOD_US": 1000000,
    "MAX_RUNTIME_US": 20000000,
}

T2L_DEFINES = ["-DSWITCH_DIAG_T2=1", "-DSWITCH_DIAG_T2L=1"] + ["-DSWITCH_T2L_%s=%d" % (key, value) for key, value in T2L_PARAMS.items()]

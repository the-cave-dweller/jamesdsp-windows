# Gathers what the program needs to run. The page of tests stays out.
file(REMOVE_RECURSE "${TO}/ui" "${TO}/assets")
file(COPY "${FROM}/ui" DESTINATION "${TO}" PATTERN "mock.js" EXCLUDE PATTERN "own.json" EXCLUDE)
file(COPY "${FROM}/assets" DESTINATION "${TO}")
file(COPY "${EXE}" "${APO}" "${FROM}/LICENSE" DESTINATION "${TO}")
file(REMOVE "${TO}/install.ps1" "${TO}/install.cmd")

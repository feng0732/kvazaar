# CMake generated Testfile for 
# Source directory: /srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src
# Build directory: /srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/build
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(BitExactConformanceCheck "/usr/bin/python3" "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/test/ci_bit_exact_check.py" "--decoder" "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/bin/umake/gcc-13.3/x86_64/release/TAppDecoder" "--encoder" "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/bin/umake/gcc-13.3/x86_64/release/TAppEncoder")
set_tests_properties(BitExactConformanceCheck PROPERTIES  _BACKTRACE_TRIPLES "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/CMakeLists.txt;199;add_test;/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/CMakeLists.txt;0;")
add_test(SHVCCheck "/usr/bin/python3" "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/test/shvc_check.py" "--decoder" "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/bin/umake/gcc-13.3/x86_64/release/TAppDecoder" "--encoder" "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/bin/umake/gcc-13.3/x86_64/release/TAppEncoder")
set_tests_properties(SHVCCheck PROPERTIES  _BACKTRACE_TRIPLES "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/CMakeLists.txt;204;add_test;/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/upstream-repo/HM-src/CMakeLists.txt;0;")
subdirs("source/Lib/TLibCommon")
subdirs("source/Lib/TLibCommonAnalyser")
subdirs("source/Lib/TLibDecoder")
subdirs("source/Lib/TLibDecoderAnalyser")
subdirs("source/Lib/TLibEncoder")
subdirs("source/Lib/Utilities")
subdirs("source/App/TAppDecoder")
subdirs("source/App/TAppDecoderAnalyser")
subdirs("source/App/TAppEncoder")
subdirs("source/App/TAppMCTSExtractor")
subdirs("source/App/Parcat")
subdirs("source/App/SEIRemovalApp")
subdirs("source/App/SEIFilmGrainApp")
subdirs("source/App/TAppDownConvert")

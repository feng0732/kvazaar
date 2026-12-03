file(REMOVE_RECURSE
  "libkvazaar_tests_lib.a"
  "libkvazaar_tests_lib.pdb"
)

# Per-language clean rules from dependency scanning.
foreach(lang C CXX)
  include(CMakeFiles/kvazaar_tests_lib.dir/cmake_clean_${lang}.cmake OPTIONAL)
endforeach()

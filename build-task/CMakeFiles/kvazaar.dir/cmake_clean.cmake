file(REMOVE_RECURSE
  ".7"
  "libkvazaar.pdb"
  "libkvazaar.so"
  "libkvazaar.so.7"
  "libkvazaar.so.7.6.0"
)

# Per-language clean rules from dependency scanning.
foreach(lang C CXX)
  include(CMakeFiles/kvazaar.dir/cmake_clean_${lang}.cmake OPTIONAL)
endforeach()

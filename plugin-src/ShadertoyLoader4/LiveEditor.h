#pragma once
#include <string>

// Opens a small multi-line editor (~12 visible lines, scrollable).
// On Apply: updates `code` and returns true. On Cancel: returns false.
bool ShaderImporter_OpenLiveEditor( std::string& code );

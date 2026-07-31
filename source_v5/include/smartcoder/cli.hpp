#pragma once

#include "smartcoder/types.hpp"

#include <iosfwd>

namespace smartcoder {

PipelineOptions parse_command_line(int argc, char** argv);
void print_usage(std::ostream& output, const char* program_name);

} // namespace smartcoder


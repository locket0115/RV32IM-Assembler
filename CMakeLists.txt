cmake_minimum_required(VERSION 3.12)
project(rv32im_assembler LANGUAGES CXX)
add_executable(assembler assembler.cpp)
set_target_properties(assembler PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

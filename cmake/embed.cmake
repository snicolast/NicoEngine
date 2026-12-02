# A file as an array of bytes in a C++ source, for a program that keeps it
# inside itself:
#   cmake -DIN=<file> -DOUT=<source> -DNAME=<array's name> -P embed.cmake
# gives `extern const unsigned char <name>[]` and `extern const unsigned
# <name>_size`
file(READ "${IN}" bytes HEX)
string(LENGTH "${bytes}" digits)
math(EXPR size "${digits} / 2")
# (a line for each 24 bytes: no compiler is given one line megabytes long)
string(REGEX REPLACE "(................................................)" "\\1\n" bytes "${bytes}")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
file(WRITE "${OUT}" "// Made by cmake/embed.cmake from ${IN}\nextern const unsigned char ${NAME}[] = {\n${bytes}\n};\nextern const unsigned ${NAME}_size = ${size};\n")

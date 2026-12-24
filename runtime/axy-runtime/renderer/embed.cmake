# A file as something C++ can #include: SPIR-V as a list of 32-bit numbers, TEXT as a raw string.
if(TEXT)
    file(READ ${INPUT} text)
    file(WRITE ${OUTPUT} "R\"AXY(${text})AXY\"\n")
else()
    file(READ ${INPUT} hex HEX)
    string(REGEX REPLACE "(..)(..)(..)(..)" "0x\\4\\3\\2\\1," words "${hex}")
    file(WRITE ${OUTPUT} "${words}\n")
endif()

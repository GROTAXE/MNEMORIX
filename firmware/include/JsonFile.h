#pragma once

#include <cstdio>
#include <cstdint>

namespace mnx {

struct JsonFileReader {
    FILE* file;
    int read() { return fgetc(file); }
    size_t readBytes(char* buffer, size_t count) { return fread(buffer,1,count,file); }
};

struct JsonFileWriter {
    FILE* file;
    size_t write(uint8_t byte) { return fputc(byte,file)==EOF?0:1; }
    size_t write(const uint8_t* data,size_t count) { return fwrite(data,1,count,file); }
};

}

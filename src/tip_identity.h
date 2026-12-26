#pragma once

#include <windows.h>

const CLSID kNineKeyClass = {0x9d71fd1c, 0x8852, 0x4d83,
                            {0xbb, 0x9a, 0xf0, 0x66, 0x01, 0x50, 0x3c, 0x44}};
const GUID kNineKeyProfile = {0xa4b925ea, 0x13ee, 0x4778,
                             {0x9b, 0xc3, 0x73, 0x33, 0x0b, 0x13, 0x09, 0xff}};
const LANGID kNineKeyLanguage = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
const wchar_t kNineKeyName[] = L"九键拼音 Beta";

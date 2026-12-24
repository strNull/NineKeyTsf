#pragma once

#include <windows.h>
#include <msctf.h>
#include <cstdio>

// Loader/activation diagnostic only. It never registers a desktop profile.
int ProbeLocalProfile(ITfKeystrokeMgr* keys, FILE* log);

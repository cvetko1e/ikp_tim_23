#pragma once
/**
 * @file platforma.h
 * Zajednički uvod za Windows i WinSock2 zaglavlja. Uključuje se pre svih ostalih
 * sistemskih zaglavlja, jer winsock2.h mora doći pre windows.h.
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00  // Windows 10: CONDITION_VARIABLE, GetTickCount64
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <stddef.h>
#include <stdint.h>

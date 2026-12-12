#pragma once
/* SPDX-License-Identifier: GPL-2.0-only
 * Host test shim for src/q2qspss/q2qspss.c (Q2Q_HOST_TEST): the sec_nvm server and the pool allocator compiled as a
 * user-mode x64 program. Zw* file calls go to the identical ntdll Nt* exports. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <winternl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#ifndef PAGE_SIZE
#define PAGE_SIZE 4096
#endif
#undef OBJ_KERNEL_HANDLE
#define OBJ_KERNEL_HANDLE 0
#ifndef FILE_OPEN_IF
#define FILE_OPEN_IF 0x00000003
#endif
#ifndef FILE_OVERWRITE_IF
#define FILE_OVERWRITE_IF 0x00000005
#endif
#ifndef FILE_CREATED
#define FILE_CREATED 0x00000002
#endif
#ifndef FILE_WRITE_TO_END_OF_FILE
#define FILE_WRITE_TO_END_OF_FILE 0xffffffff
#endif
#define POOL_FLAG_NON_PAGED 0x40
#define KeMemoryBarrier() MemoryBarrier()
typedef int KEVENT;
typedef ULONG64 ULONG64_;

NTSTATUS NTAPI NtReadFile(HANDLE, HANDLE, PVOID, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG, PLARGE_INTEGER, PULONG);
NTSTATUS NTAPI NtWriteFile(HANDLE, HANDLE, PVOID, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG, PLARGE_INTEGER, PULONG);
#define ZwCreateFile NtCreateFile
#define ZwReadFile NtReadFile
#define ZwWriteFile NtWriteFile
#define ZwClose NtClose
#define ZwFlushBuffersFile NtFlushBuffersFile
#define ZwDeleteFile NtDeleteFile

static __inline PVOID ExAllocatePool2(ULONG64 flags, SIZE_T n, ULONG tag) { (void)flags; (void)tag; return calloc(1, n); }
static __inline void ExFreePoolWithTag(PVOID p, ULONG tag) { (void)tag; free(p); }
static __inline SIZE_T HostCompare(const void *a, const void *b, SIZE_T n)
{
    SIZE_T i = 0;
    while (i < n && ((const UCHAR *)a)[i] == ((const UCHAR *)b)[i]) i++;
    return i;
}
#define RtlCompareMemory HostCompare

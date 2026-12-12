#pragma once
/* host test shim (q2qspss sec_nvm server): user-mode strsafe in place of the kernel ntstrsafe */
#include <strsafe.h>
#define RtlStringCbVPrintfA StringCbVPrintfA
#define RtlStringCbPrintfA StringCbPrintfA
#define RtlStringCbPrintfW StringCbPrintfW
#define RtlStringCbLengthA StringCbLengthA

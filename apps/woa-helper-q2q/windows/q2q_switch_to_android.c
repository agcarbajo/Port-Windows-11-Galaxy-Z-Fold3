/*
 * q2q_switch_to_android - Windows-side "Switch to Android" for the Samsung Galaxy Z Fold3 (q2q).
 *
 * Counterpart of the WOA Helper quickboot (https://github.com/n00b69/woa-helper, WOA Helper
 * License 1.0, see ../LICENSE and ../NOTICE.md), which pairs with the "sta" tool by Bibarub.
 * This is an independent implementation (no sta code is used): the disk identity and the
 * bounded boot write follow the project's own scripts/q2q_recovery_return.c.
 *
 * It writes ONE verified Android boot image to the phone's own `boot` partition:
 *   - the disk and partition are found by GPT partition NAME and GUID (never by drive letter
 *     or disk number); exactly one `boot` may exist across all disks, and its disk must be the
 *     disk that holds the running WINQ2Q Windows volume, an internal UFS disk (BusTypeUfs,
 *     not removable, 4096-byte sectors) with the exact q2q layout (boot/esp/win names, GUIDs,
 *     offsets and sizes);
 *   - the image must be an Android boot image ("ANDROID!"), no larger than the partition,
 *     a 4096-byte multiple, with the SHA-256 given on the command line, and not a UEFI image;
 *   - the current boot is backed up to a new offline file and that file is hash-checked
 *     before the write; the image is zero-padded to the exact partition size in memory;
 *   - the write is bounded to the partition, flushed, and the full partition is hashed ONCE.
 * Only the boot partition is ever opened for writing. A normal restart (no force) is
 * requested only with --reboot and only after the readback matched.
 *
 *   q2q_switch_to_android.exe --self-test
 *   q2q_switch_to_android.exe --identify
 *   q2q_switch_to_android.exe --image <file> --sha256 <hex> [--backup-dir <dir>] [--yes] [--reboot]
 */
#include <windows.h>
#include <winioctl.h>
#include <bcrypt.h>
#include <strsafe.h>
#include <stddef.h>
#include <stdio.h>
#include <wchar.h>

#define BOOT_OFFSET 408879104LL
#define BOOT_SIZE 100663296UL
#define DISK_SIZE 255345033216LL
#define WIN_OFFSET 77100744704LL
#define WIN_SIZE 178244268032LL
#define ESP_OFFSET 76563873792LL
#define ESP_SIZE 536870912LL
#define PARTITIONS 38
#define SECTOR 4096UL
#define CHUNK 1048576UL
#define MAX_DISKS 64

/* Unique GUIDs of this unit (same values as scripts/q2q_recovery_return.c); boot type == unique. */
static const GUID boot_guid = {0x20117f86, 0xe985, 0x4357, {0xb9,0xee,0x37,0x4b,0xc1,0xd8,0x48,0x7d}};
static const GUID win_guid = {0x30364d1e, 0xb879, 0x49e5, {0xa2,0xa0,0x30,0x5e,0xa0,0x83,0xd9,0x96}};
static const GUID esp_guid = {0xb1971393, 0xf25f, 0x474e, {0xb2,0xe6,0x4b,0x26,0x1b,0x59,0x49,0x3a}};
static const GUID esp_type = {0xc12a7328, 0xf81f, 0x11d2, {0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b}};
static const GUID basic_type = {0xebd0a0a2, 0xb9e5, 0x4433, {0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7}};
/* Full-partition SHA-256 of known images (project evidence). */
static const char stock_boot_hex[] = "192c3d57d30e267bc899bd53150590382d226bee31edb621fdaf709826373a1e";
static const char eu3e_uefi_hex[] = "e445d3085b21dc1986173c5b9b91938d24de534f393b9a260b55873838edbee4";

static BOOL guid_equal(const GUID *a, const GUID *b) { return memcmp(a, b, sizeof(*a)) == 0; }

static BOOL name_is(const PARTITION_INFORMATION_EX *p, const WCHAR *name)
{
    return p->PartitionStyle == PARTITION_STYLE_GPT && wcsncmp(p->Gpt.Name, name, 36) == 0;
}

static BOOL entry_match(const PARTITION_INFORMATION_EX *p, const WCHAR *name, LONGLONG offset, LONGLONG size, const GUID *id, const GUID *type)
{
    return name_is(p, name) && p->StartingOffset.QuadPart == offset && p->PartitionLength.QuadPart == size
        && guid_equal(&p->Gpt.PartitionId, id) && guid_equal(&p->Gpt.PartitionType, type);
}

/* Counts entries named `boot` and entries carrying the boot GUID (as unique or type id). */
static void count_boot(const DRIVE_LAYOUT_INFORMATION_EX *layout, DWORD *named, DWORD *guided)
{
    for (DWORD i = 0; i < layout->PartitionCount; ++i) {
        const PARTITION_INFORMATION_EX *p = &layout->PartitionEntry[i];
        if (p->PartitionStyle != PARTITION_STYLE_GPT) continue;
        if (_wcsnicmp(p->Gpt.Name, L"boot", 4) == 0) ++*named;   /* boot, BOOT, boot_a, boot_b ... */
        if (guid_equal(&p->Gpt.PartitionId, &boot_guid) || guid_equal(&p->Gpt.PartitionType, &boot_guid)) ++*guided;
    }
}

/* Exact q2q layout: GPT, 38 entries, one boot/esp/win each with name, GUIDs, bounds. */
static DWORD validate_layout(const DRIVE_LAYOUT_INFORMATION_EX *layout, DWORD bytes)
{
    SIZE_T prefix = offsetof(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry);
    DWORD boots = 0, esps = 0, wins = 0;
    if (bytes < prefix || layout->PartitionStyle != PARTITION_STYLE_GPT || layout->PartitionCount != PARTITIONS
        || bytes < prefix + PARTITIONS * sizeof(PARTITION_INFORMATION_EX))
        return ERROR_INVALID_DATA;
    for (DWORD i = 0; i < layout->PartitionCount; ++i) {
        const PARTITION_INFORMATION_EX *p = &layout->PartitionEntry[i];
        if (p->PartitionStyle != PARTITION_STYLE_GPT) return ERROR_INVALID_DATA;
        if (_wcsnicmp(p->Gpt.Name, L"boot", 4) == 0 || guid_equal(&p->Gpt.PartitionId, &boot_guid)) {
            if (!entry_match(p, L"boot", BOOT_OFFSET, BOOT_SIZE, &boot_guid, &boot_guid)) return ERROR_INVALID_DATA;
            ++boots;
        }
        if (name_is(p, L"esp") || guid_equal(&p->Gpt.PartitionId, &esp_guid)) {
            if (!entry_match(p, L"esp", ESP_OFFSET, ESP_SIZE, &esp_guid, &esp_type)) return ERROR_INVALID_DATA;
            ++esps;
        }
        if (name_is(p, L"win") || guid_equal(&p->Gpt.PartitionId, &win_guid)) {
            if (!entry_match(p, L"win", WIN_OFFSET, WIN_SIZE, &win_guid, &basic_type)) return ERROR_INVALID_DATA;
            ++wins;
        }
    }
    return boots == 1 && esps == 1 && wins == 1 ? NO_ERROR : ERROR_INVALID_DATA;
}

static BOOL write_extent_valid(ULONGLONG offset, DWORD length)
{
    return length == CHUNK && offset >= BOOT_OFFSET && offset <= BOOT_OFFSET + BOOT_SIZE - CHUNK && (offset - BOOT_OFFSET) % CHUNK == 0;
}

/* Android boot image: header magic, larger than one sector, <= partition, sector multiple. */
static DWORD validate_image(const BYTE *data, ULONGLONG size)
{
    if (size <= SECTOR || size > BOOT_SIZE || size % SECTOR) return ERROR_INVALID_DATA;
    if (memcmp(data, "ANDROID!", 8) != 0) return ERROR_BAD_FORMAT;
    return NO_ERROR;
}

static BOOL parse_hex32(const WCHAR *text, BYTE out[32])
{
    if (!text || wcslen(text) != 64) return FALSE;
    for (int i = 0; i < 32; ++i) {
        unsigned v = 0;
        for (int j = 0; j < 2; ++j) {
            WCHAR c = text[2 * i + j];
            v <<= 4;
            if (c >= L'0' && c <= L'9') v |= (unsigned)(c - L'0');
            else if (c >= L'a' && c <= L'f') v |= (unsigned)(c - L'a' + 10);
            else if (c >= L'A' && c <= L'F') v |= (unsigned)(c - L'A' + 10);
            else return FALSE;
        }
        out[i] = (BYTE)v;
    }
    return TRUE;
}

static void hex(const BYTE d[32], char out[65])
{
    for (int i = 0; i < 32; ++i) StringCchPrintfA(out + 2 * i, 3, "%02x", d[i]);
}

static DWORD sha256_buffer(const BYTE *data, ULONGLONG size, BYTE digest[32])
{
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE h = NULL;
    DWORD error = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0 ? ERROR_GEN_FAILURE : NO_ERROR;
    if (!error && BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0) < 0) error = ERROR_GEN_FAILURE;
    for (ULONGLONG done = 0; !error && done < size; done += CHUNK) {
        ULONG n = (ULONG)(size - done < CHUNK ? size - done : CHUNK);
        if (BCryptHashData(h, (PUCHAR)(data + done), n, 0) < 0) error = ERROR_GEN_FAILURE;
    }
    if (!error && BCryptFinishHash(h, digest, 32, 0) < 0) error = ERROR_GEN_FAILURE;
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return error;
}

static DWORD seek(HANDLE f, LONGLONG offset)
{
    LARGE_INTEGER p; p.QuadPart = offset;
    return SetFilePointerEx(f, p, NULL, FILE_BEGIN) ? NO_ERROR : GetLastError();
}

/* Reads exactly the boot partition into buf (BOOT_SIZE bytes, page aligned). */
static DWORD read_boot(HANDLE disk, BYTE *buf)
{
    DWORD error = seek(disk, BOOT_OFFSET);
    for (DWORD done = 0; !error && done < BOOT_SIZE; done += CHUNK) {
        DWORD n;
        if (!ReadFile(disk, buf + done, CHUNK, &n, NULL)) error = GetLastError();
        else if (n != CHUNK) error = ERROR_HANDLE_EOF;
    }
    return error;
}

static DWORD write_boot(HANDLE disk, const BYTE *buf)
{
    DWORD error = seek(disk, BOOT_OFFSET);
    for (DWORD done = 0; !error && done < BOOT_SIZE; done += CHUNK) {
        DWORD n;
        if (!write_extent_valid(BOOT_OFFSET + done, CHUNK)) error = ERROR_INVALID_DATA;
        else if (!WriteFile(disk, buf + done, CHUNK, &n, NULL)) error = GetLastError();
        else if (n != CHUNK) error = ERROR_WRITE_FAULT;
    }
    if (!error && !FlushFileBuffers(disk)) error = GetLastError();
    return error;
}

static DWORD running_system(DWORD *os_disk)
{
    WCHAR windows[MAX_PATH], root[4], label[64], vendor[64], model[64], volume_path[16];
    BYTE buffer[4096];
    DWORD bytes, size;
    UINT length = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
    if (length < 3 || length >= ARRAYSIZE(windows) || windows[1] != L':' || windows[2] != L'\\') return ERROR_INVALID_DATA;
    memcpy(root, windows, 3 * sizeof(WCHAR)); root[3] = 0;
    if (!GetVolumeInformationW(root, label, ARRAYSIZE(label), NULL, NULL, NULL, NULL, 0)) return GetLastError();
    if (wcscmp(label, L"WINQ2Q") != 0) { wprintf(L"running Windows volume label is '%s', not WINQ2Q\n", label); return ERROR_INVALID_DATA; }
    size = sizeof(vendor);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemManufacturer", RRF_RT_REG_SZ, NULL, vendor, &size) != ERROR_SUCCESS) return ERROR_INVALID_DATA;
    size = sizeof(model);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName", RRF_RT_REG_SZ, NULL, model, &size) != ERROR_SUCCESS) return ERROR_INVALID_DATA;
    if (wcscmp(vendor, L"Samsung") != 0 || wcscmp(model, L"Galaxy Z Fold3") != 0) { wprintf(L"SMBIOS is '%s' / '%s', not Samsung / Galaxy Z Fold3\n", vendor, model); return ERROR_INVALID_DATA; }
    if (FAILED(StringCchPrintfW(volume_path, ARRAYSIZE(volume_path), L"\\\\.\\%c:", root[0]))) return ERROR_INSUFFICIENT_BUFFER;
    HANDLE v = CreateFileW(volume_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (v == INVALID_HANDLE_VALUE) return GetLastError();
    BOOL ok = DeviceIoControl(v, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, buffer, sizeof(buffer), &bytes, NULL);
    DWORD error = ok ? NO_ERROR : GetLastError();
    CloseHandle(v);
    if (error) return error;
    const VOLUME_DISK_EXTENTS *e = (const VOLUME_DISK_EXTENTS *)buffer;
    if (bytes < offsetof(VOLUME_DISK_EXTENTS, Extents) + sizeof(DISK_EXTENT) || e->NumberOfDiskExtents != 1
        || e->Extents[0].StartingOffset.QuadPart != WIN_OFFSET || e->Extents[0].ExtentLength.QuadPart != WIN_SIZE)
        return ERROR_INVALID_DATA;
    *os_disk = e->Extents[0].DiskNumber;
    return NO_ERROR;
}

/* Internal UFS check on an open disk handle; prints what it saw. */
static DWORD validate_disk(HANDLE disk, DWORD os_disk, BOOL verbose)
{
    BYTE buffer[65536];
    DWORD bytes;
    GET_LENGTH_INFORMATION length;
    STORAGE_DEVICE_NUMBER number;
    STORAGE_PROPERTY_QUERY query = {StorageDeviceProperty, PropertyStandardQuery, {0}};
    DISK_GEOMETRY_EX geometry;
    if (!DeviceIoControl(disk, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &number, sizeof(number), &bytes, NULL)) return GetLastError();
    if (number.DeviceType != FILE_DEVICE_DISK || number.DeviceNumber != os_disk) { if (verbose) wprintf(L"  not the disk of the running WINQ2Q volume\n"); return ERROR_INVALID_DATA; }
    if (!DeviceIoControl(disk, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buffer, sizeof(buffer), &bytes, NULL)) return GetLastError();
    const STORAGE_DEVICE_DESCRIPTOR *d = (const STORAGE_DEVICE_DESCRIPTOR *)buffer;
    if (bytes < sizeof(*d)) return ERROR_INVALID_DATA;
    if (verbose) wprintf(L"  bus type %d, removable %d\n", (int)d->BusType, (int)d->RemovableMedia);
    if (d->BusType != BusTypeUfs || d->RemovableMedia) { if (verbose) wprintf(L"  not an internal UFS disk (need BusTypeUfs=%d, fixed)\n", (int)BusTypeUfs); return ERROR_INVALID_DATA; }
    if (!DeviceIoControl(disk, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &geometry, sizeof(geometry), &bytes, NULL)) return GetLastError();
    if (geometry.Geometry.BytesPerSector != SECTOR) { if (verbose) wprintf(L"  sector size %lu != 4096\n", geometry.Geometry.BytesPerSector); return ERROR_INVALID_DATA; }
    if (!DeviceIoControl(disk, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &length, sizeof(length), &bytes, NULL)) return GetLastError();
    if (bytes != sizeof(length) || length.Length.QuadPart != DISK_SIZE) { if (verbose) wprintf(L"  disk size %lld != %lld\n", length.Length.QuadPart, DISK_SIZE); return ERROR_INVALID_DATA; }
    if (!DeviceIoControl(disk, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, buffer, sizeof(buffer), &bytes, NULL)) return GetLastError();
    DWORD error = validate_layout((const DRIVE_LAYOUT_INFORMATION_EX *)buffer, bytes);
    if (error && verbose) wprintf(L"  GPT layout is not the exact q2q layout (boot/esp/win name, GUID, bounds)\n");
    return error;
}

/* Scans every disk; exactly one `boot` (by name or GUID) may exist. Returns its disk path. */
static DWORD find_boot_disk(WCHAR *path, SIZE_T capacity, DWORD os_disk)
{
    BYTE buffer[65536];
    DWORD named = 0, guided = 0, found = MAXDWORD;
    for (DWORD i = 0; i < MAX_DISKS; ++i) {
        WCHAR p[32];
        DWORD bytes, n = 0, g = 0;
        StringCchPrintfW(p, ARRAYSIZE(p), L"\\\\.\\PhysicalDrive%lu", i);
        HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) continue;
            wprintf(L"cannot open %s (error %lu); cannot prove a unique boot, refusing\n", p, e);
            return e;
        }
        BOOL ok = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, buffer, sizeof(buffer), &bytes, NULL);
        DWORD e = ok ? NO_ERROR : GetLastError();
        CloseHandle(h);
        if (e == ERROR_NOT_READY || e == ERROR_NO_MEDIA_IN_DRIVE) continue;   /* empty reader: no partitions */
        if (e) { wprintf(L"cannot read the layout of %s (error %lu); refusing\n", p, e); return e; }
        const DRIVE_LAYOUT_INFORMATION_EX *layout = (const DRIVE_LAYOUT_INFORMATION_EX *)buffer;
        if (layout->PartitionStyle != PARTITION_STYLE_GPT) continue;
        count_boot(layout, &n, &g);
        if (n || g) { found = i; named += n; guided += g; }
    }
    if (named != 1 || guided != 1 || found == MAXDWORD) {
        wprintf(L"found %lu partition(s) named boot* and %lu with the boot GUID; exactly one of each is required\n", named, guided);
        return ERROR_INVALID_DATA;
    }
    if (found != os_disk) { wprintf(L"the boot partition is not on the disk of the running WINQ2Q Windows\n"); return ERROR_INVALID_DATA; }
    return FAILED(StringCchPrintfW(path, capacity, L"\\\\.\\PhysicalDrive%lu", found)) ? ERROR_INSUFFICIENT_BUFFER : NO_ERROR;
}

static DWORD identify(WCHAR *path, SIZE_T capacity)
{
    DWORD os_disk = MAXDWORD;
    DWORD error = running_system(&os_disk);
    if (error) { wprintf(L"running system is not the q2q WINQ2Q Windows (error %lu)\n", error); return error; }
    error = find_boot_disk(path, capacity, os_disk);
    if (error) return error;
    HANDLE disk = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (disk == INVALID_HANDLE_VALUE) return GetLastError();
    wprintf(L"candidate disk holds the running WINQ2Q volume and the only boot partition\n");
    error = validate_disk(disk, os_disk, TRUE);
    CloseHandle(disk);
    if (!error) wprintf(L"IDENTIFIED: internal UFS, exact q2q GPT; boot at offset %lld size %lu\n", BOOT_OFFSET, BOOT_SIZE);
    return error;
}

static DWORD load_image(const WCHAR *file, BYTE *buf, ULONGLONG *size)
{
    LARGE_INTEGER s;
    HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD error = GetFileSizeEx(f, &s) ? NO_ERROR : GetLastError();
    if (!error && (s.QuadPart <= 0 || (ULONGLONG)s.QuadPart > BOOT_SIZE)) error = ERROR_FILE_TOO_LARGE;
    for (ULONGLONG done = 0; !error && done < (ULONGLONG)s.QuadPart; ) {
        DWORD n;
        DWORD want = (DWORD)((ULONGLONG)s.QuadPart - done < CHUNK ? (ULONGLONG)s.QuadPart - done : CHUNK);
        if (!ReadFile(f, buf + done, want, &n, NULL)) error = GetLastError();
        else if (n != want) error = ERROR_HANDLE_EOF;
        else done += n;
    }
    CloseHandle(f);
    *size = (ULONGLONG)s.QuadPart;
    return error;
}

static DWORD save_backup(const WCHAR *dir, const BYTE *buf, const char *digest_hex, WCHAR *out, SIZE_T capacity)
{
    SYSTEMTIME t;
    GetSystemTime(&t);
    if (!CreateDirectoryW(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return GetLastError();
    if (FAILED(StringCchPrintfW(out, capacity, L"%s\\boot-before-%04u%02u%02uT%02u%02u%02uZ.img", dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond))) return ERROR_INSUFFICIENT_BUFFER;
    HANDLE f = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_FLAG_WRITE_THROUGH, NULL);
    if (f == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD error = NO_ERROR;
    for (DWORD done = 0; !error && done < BOOT_SIZE; done += CHUNK) {
        DWORD n;
        if (!WriteFile(f, buf + done, CHUNK, &n, NULL)) error = GetLastError();
        else if (n != CHUNK) error = ERROR_WRITE_FAULT;
    }
    if (!error && !FlushFileBuffers(f)) error = GetLastError();
    CloseHandle(f);
    if (error) return error;
    /* Re-read the backup file and compare with the partition hash. */
    BYTE *check = VirtualAlloc(NULL, BOOT_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ULONGLONG size = 0;
    BYTE d[32];
    char h[65];
    if (!check) return ERROR_NOT_ENOUGH_MEMORY;
    error = load_image(out, check, &size);
    if (!error && size != BOOT_SIZE) error = ERROR_INVALID_DATA;
    if (!error) error = sha256_buffer(check, BOOT_SIZE, d);
    VirtualFree(check, 0, MEM_RELEASE);
    if (error) return error;
    hex(d, h);
    if (strcmp(h, digest_hex) != 0) return ERROR_CRC;
    WCHAR side[MAX_PATH + 8];
    if (FAILED(StringCchPrintfW(side, ARRAYSIZE(side), L"%s.sha256", out))) return ERROR_INSUFFICIENT_BUFFER;
    f = CreateFileW(side, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_FLAG_WRITE_THROUGH, NULL);
    if (f == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD n;
    error = WriteFile(f, digest_hex, 64, &n, NULL) && n == 64 ? NO_ERROR : ERROR_WRITE_FAULT;
    CloseHandle(f);
    return error;
}

static DWORD request_restart(void)
{
    HANDLE token;
    TOKEN_PRIVILEGES desired = {0}, previous = {0};
    DWORD size = sizeof(previous);
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return GetLastError();
    desired.PrivilegeCount = 1;
    DWORD error = LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &desired.Privileges[0].Luid) ? NO_ERROR : GetLastError();
    desired.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL adjusted = FALSE;
    if (!error) {
        SetLastError(NO_ERROR);
        adjusted = AdjustTokenPrivileges(token, FALSE, &desired, sizeof(previous), &previous, &size);
        error = GetLastError();
    }
    if (!error && !InitiateSystemShutdownExW(NULL, L"q2q switch to Android (verified boot write)", 0, FALSE, TRUE, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED)) error = GetLastError();
    if (adjusted && !AdjustTokenPrivileges(token, FALSE, &previous, 0, NULL, NULL) && !error) error = GetLastError();
    CloseHandle(token);
    return error;
}

static int switch_to_android(const WCHAR *image, const WCHAR *sha_text, const WCHAR *backup_dir, BOOL yes, BOOL reboot)
{
    WCHAR path[64], backup[MAX_PATH], default_dir[MAX_PATH];
    BYTE want[32], d[32];
    char want_hex[65], cur_hex[65], new_hex[65], after_hex[65];
    ULONGLONG size = 0;
    DWORD os_disk = MAXDWORD, error;
    if (!parse_hex32(sha_text, want)) { wprintf(L"--sha256 must be 64 hex digits\n"); return ERROR_INVALID_PARAMETER; }
    hex(want, want_hex);
    if (strcmp(want_hex, eu3e_uefi_hex) == 0) { wprintf(L"that hash is the EU3e UEFI, not an Android boot image; refusing\n"); return ERROR_INVALID_DATA; }
    if (!backup_dir) {
        UINT n = GetWindowsDirectoryW(default_dir, ARRAYSIZE(default_dir));
        if (n < 3 || n >= ARRAYSIZE(default_dir)) return ERROR_INVALID_DATA;
        default_dir[3] = 0;
        if (FAILED(StringCchCatW(default_dir, ARRAYSIZE(default_dir), L"q2q-dualboot"))) return ERROR_INSUFFICIENT_BUFFER;
        CreateDirectoryW(default_dir, NULL);
        if (FAILED(StringCchCatW(default_dir, ARRAYSIZE(default_dir), L"\\backups"))) return ERROR_INSUFFICIENT_BUFFER;
        backup_dir = default_dir;
    }
    BYTE *img = VirtualAlloc(NULL, BOOT_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);   /* zero-filled */
    BYTE *cur = VirtualAlloc(NULL, BOOT_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!img || !cur) return ERROR_NOT_ENOUGH_MEMORY;
    error = load_image(image, img, &size);
    if (error) { wprintf(L"cannot read image (error %lu)\n", error); return error; }
    if ((error = validate_image(img, size)) != NO_ERROR) { wprintf(L"image is not an Android boot image of 4096-byte multiple <= %lu bytes\n", BOOT_SIZE); return error; }
    if ((error = sha256_buffer(img, size, d)) != NO_ERROR) return error;
    if (memcmp(d, want, 32) != 0) { char g[65]; hex(d, g); wprintf(L"image SHA-256 %S does not match --sha256 %S\n", g, want_hex); return ERROR_CRC; }
    if ((error = sha256_buffer(img, BOOT_SIZE, d)) != NO_ERROR) return error;   /* padded */
    hex(d, new_hex);
    wprintf(L"image ok: %llu bytes, sha256 %S, padded partition sha256 %S%s\n", size, want_hex, new_hex, strcmp(new_hex, stock_boot_hex) == 0 ? L" (stock F926BXXSJJZH3 boot)" : L"");

    if ((error = identify(path, ARRAYSIZE(path))) != NO_ERROR) return error;
    if ((error = running_system(&os_disk)) != NO_ERROR) return error;
    HANDLE disk = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, NULL);
    if (disk == INVALID_HANDLE_VALUE) return GetLastError();
    error = validate_disk(disk, os_disk, FALSE);
    if (!error) error = read_boot(disk, cur);
    if (!error) error = sha256_buffer(cur, BOOT_SIZE, d);
    if (error) { CloseHandle(disk); wprintf(L"disk validation/read failed (error %lu)\n", error); return error; }
    hex(d, cur_hex);
    wprintf(L"current boot sha256 %S%s\n", cur_hex, strcmp(cur_hex, eu3e_uefi_hex) == 0 ? L" (EU3e UEFI)" : L"");
    if (strcmp(cur_hex, new_hex) == 0) { CloseHandle(disk); wprintf(L"boot already holds this image; nothing written\n"); return reboot ? (int)request_restart() : 0; }
    if ((error = save_backup(backup_dir, cur, cur_hex, backup, ARRAYSIZE(backup))) != NO_ERROR) { CloseHandle(disk); wprintf(L"backup failed (error %lu); nothing written\n", error); return error; }
    wprintf(L"backup verified: %s\n", backup);
    if (!yes) {
        WCHAR answer[16] = {0};
        wprintf(L"Type ANDROID to write this image to the phone's boot partition: ");
        if (!fgetws(answer, ARRAYSIZE(answer), stdin) || wcsncmp(answer, L"ANDROID", 7) != 0 || (answer[7] != L'\n' && answer[7] != 0)) { CloseHandle(disk); wprintf(L"cancelled; nothing written\n"); return ERROR_CANCELLED; }
    }
    error = validate_disk(disk, os_disk, FALSE);   /* revalidate right before the write */
    if (!error) error = write_boot(disk, img);
    if (!error) error = read_boot(disk, cur);       /* ONE full readback */
    if (!error) error = sha256_buffer(cur, BOOT_SIZE, d);
    CloseHandle(disk);
    if (error) { wprintf(L"WRITE OR READBACK FAILED (error %lu). DO NOT REBOOT. Backup: %s\n", error, backup); return error; }
    hex(d, after_hex);
    if (strcmp(after_hex, new_hex) != 0) { wprintf(L"READBACK MISMATCH %S != %S. DO NOT REBOOT. Backup: %s\n", after_hex, new_hex, backup); return ERROR_CRC; }
    wprintf(L"READBACK_OK %S\n", after_hex);
    VirtualFree(img, 0, MEM_RELEASE);
    VirtualFree(cur, 0, MEM_RELEASE);
    return reboot ? (int)request_restart() : 0;
}

static int self_test(void)
{
    BYTE buffer[offsetof(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry) + PARTITIONS * sizeof(PARTITION_INFORMATION_EX)] = {0};
    DRIVE_LAYOUT_INFORMATION_EX *layout = (DRIVE_LAYOUT_INFORMATION_EX *)buffer;
    layout->PartitionStyle = PARTITION_STYLE_GPT; layout->PartitionCount = PARTITIONS;
    for (DWORD i = 0; i < PARTITIONS; ++i) {
        PARTITION_INFORMATION_EX *p = &layout->PartitionEntry[i];
        p->PartitionStyle = PARTITION_STYLE_GPT; p->PartitionNumber = i + 1;
        p->StartingOffset.QuadPart = (LONGLONG)(i + 1) * SECTOR; p->PartitionLength.QuadPart = SECTOR;
        StringCchPrintfW(p->Gpt.Name, 36, L"part%lu", i + 1);
        p->Gpt.PartitionId.Data1 = 0x1000 + i; p->Gpt.PartitionType = p->Gpt.PartitionId;
    }
    const WCHAR *names[] = {L"boot", L"esp", L"win"};
    const DWORD index[] = {18, 36, 37};
    const LONGLONG offsets[] = {BOOT_OFFSET, ESP_OFFSET, WIN_OFFSET}, sizes[] = {BOOT_SIZE, ESP_SIZE, WIN_SIZE};
    const GUID *ids[] = {&boot_guid, &esp_guid, &win_guid}, *types[] = {&boot_guid, &esp_type, &basic_type};
    for (int i = 0; i < 3; ++i) {
        PARTITION_INFORMATION_EX *p = &layout->PartitionEntry[index[i]];
        p->StartingOffset.QuadPart = offsets[i]; p->PartitionLength.QuadPart = sizes[i];
        p->Gpt.PartitionId = *ids[i]; p->Gpt.PartitionType = *types[i];
        StringCchCopyW(p->Gpt.Name, 36, names[i]);
    }
    if (validate_layout(layout, sizeof(buffer)) != NO_ERROR) return 1;
    if (validate_layout(layout, sizeof(buffer) - 1) == NO_ERROR) return 2;
    for (int i = 0; i < 3; ++i) {
        PARTITION_INFORMATION_EX *p = &layout->PartitionEntry[index[i]], saved = *p;
        ++p->StartingOffset.QuadPart; if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 3; *p = saved;
        ++p->PartitionLength.QuadPart; if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 4; *p = saved;
        ++p->Gpt.PartitionId.Data1; if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 5; *p = saved;
        ++p->Gpt.PartitionType.Data1; if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 6; *p = saved;
        p->Gpt.Name[0] = L'x'; if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 7; *p = saved;
    }
    /* A second partition named boot_a (A/B-style) or a second boot GUID must be refused. */
    PARTITION_INFORMATION_EX saved = layout->PartitionEntry[5];
    StringCchCopyW(layout->PartitionEntry[5].Gpt.Name, 36, L"boot_a");
    if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 8;
    layout->PartitionEntry[5] = saved;
    layout->PartitionEntry[5].Gpt.PartitionId = boot_guid;
    if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 9;
    layout->PartitionEntry[5] = saved;
    DWORD named = 0, guided = 0;
    count_boot(layout, &named, &guided);
    if (named != 1 || guided != 1) return 10;
    layout->PartitionCount = PARTITIONS - 1;
    if (validate_layout(layout, sizeof(buffer)) == NO_ERROR) return 11;
    layout->PartitionCount = PARTITIONS;
    /* Exact write bounds. */
    if (!write_extent_valid(BOOT_OFFSET, CHUNK) || !write_extent_valid(BOOT_OFFSET + BOOT_SIZE - CHUNK, CHUNK)
        || write_extent_valid(BOOT_OFFSET - CHUNK, CHUNK) || write_extent_valid(BOOT_OFFSET + BOOT_SIZE, CHUNK)
        || write_extent_valid(BOOT_OFFSET + 1, CHUNK) || write_extent_valid(BOOT_OFFSET, CHUNK + 1)) return 12;
    /* Image rules. */
    BYTE *img = VirtualAlloc(NULL, BOOT_SIZE + SECTOR, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!img) return 13;
    memcpy(img, "ANDROID!", 8);
    if (validate_image(img, 8 * CHUNK) != NO_ERROR || validate_image(img, BOOT_SIZE) != NO_ERROR) return 14;
    if (validate_image(img, BOOT_SIZE + SECTOR) == NO_ERROR || validate_image(img, 8 * CHUNK + 1) == NO_ERROR || validate_image(img, SECTOR) == NO_ERROR) return 15;
    img[0] = 'X';
    if (validate_image(img, 8 * CHUNK) == NO_ERROR) return 16;
    VirtualFree(img, 0, MEM_RELEASE);
    BYTE h[32];
    if (!parse_hex32(L"192C3D57d30e267bc899bd53150590382d226bee31edb621fdaf709826373a1e", h) || parse_hex32(L"192c", h) || parse_hex32(L"g92c3d57d30e267bc899bd53150590382d226bee31edb621fdaf709826373a1e", h)) return 17;
    char back[65]; hex(h, back);
    if (strcmp(back, stock_boot_hex) != 0) return 18;
    puts("Layout name/GUID/type/bounds/duplicate/boot_a, write bounds, image and hash parsing tests passed; no disk opened");
    return 0;
}

static void usage(void)
{
    wprintf(L"usage:\n  q2q_switch_to_android --self-test\n  q2q_switch_to_android --identify\n"
            L"  q2q_switch_to_android --image <android-boot.img> --sha256 <hex> [--backup-dir <dir>] [--yes] [--reboot]\n");
}

int wmain(int argc, WCHAR **argv)
{
    if (argc == 2 && wcscmp(argv[1], L"--self-test") == 0) return self_test();
#ifndef _M_ARM64
    (void)switch_to_android; (void)identify; (void)usage;
    wprintf(L"this build only runs --self-test; use the ARM64 build on the phone\n");
    return ERROR_NOT_SUPPORTED;
#else
    const WCHAR *image = NULL, *sha = NULL, *dir = NULL;
    BOOL yes = FALSE, reboot = FALSE, ident = FALSE;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--identify") == 0) ident = TRUE;
        else if (wcscmp(argv[i], L"--yes") == 0) yes = TRUE;
        else if (wcscmp(argv[i], L"--reboot") == 0) reboot = TRUE;
        else if (wcscmp(argv[i], L"--image") == 0 && i + 1 < argc) image = argv[++i];
        else if (wcscmp(argv[i], L"--sha256") == 0 && i + 1 < argc) sha = argv[++i];
        else if (wcscmp(argv[i], L"--backup-dir") == 0 && i + 1 < argc) dir = argv[++i];
        else { usage(); return ERROR_INVALID_PARAMETER; }
    }
    if (ident) { WCHAR path[64]; return (int)identify(path, ARRAYSIZE(path)); }
    if (!image || !sha) { usage(); return ERROR_INVALID_PARAMETER; }
    return switch_to_android(image, sha, dir, yes, reboot);
#endif
}

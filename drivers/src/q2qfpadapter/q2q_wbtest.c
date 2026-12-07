/* SPDX-License-Identifier: GPL-2.0-only
 * q2q_wbtest (2026-12-07): Windows Biometric Framework client check for the q2q fingerprint unit.
 * usage: q2q_wbtest units                  list the fingerprint units (WinBioEnumBiometricUnits)
 *        q2q_wbtest identify SECONDS       system-pool session, WinBioIdentify on a worker thread, cancelled after SECONDS
 */
#include <windows.h>
#include <winbio.h>
#include <stdio.h>

static WINBIO_SESSION_HANDLE Session;
static HRESULT IdentifyHr = E_PENDING;
static WINBIO_UNIT_ID IdentifyUnit;
static WINBIO_REJECT_DETAIL IdentifyReject;

static DWORD WINAPI IdentifyThread(LPVOID p)
{
    WINBIO_IDENTITY id;
    WINBIO_BIOMETRIC_SUBTYPE sub = 0;
    UNREFERENCED_PARAMETER(p);
    ZeroMemory(&id, sizeof(id));
    IdentifyHr = WinBioIdentify(Session, &IdentifyUnit, &id, &sub, &IdentifyReject);
    printf("identify hr=0x%08lx unit=%lu reject=0x%lx idtype=%lu sub=%u\n", IdentifyHr, IdentifyUnit, IdentifyReject, id.Type, sub);
    return 0;
}

int main(int argc, char **argv)
{
    PWINBIO_UNIT_SCHEMA units = NULL;
    SIZE_T n = 0, i;
    HRESULT hr;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) { printf("usage: see source\n"); return 2; }
    hr = WinBioEnumBiometricUnits(WINBIO_TYPE_FINGERPRINT, &units, &n);
    printf("units hr=0x%08lx count=%zu\n", hr, n);
    for (i = 0; SUCCEEDED(hr) && i < n; i++) {
        printf("  unit %lu pool %lu subtype %lu caps 0x%lx device '%ls' desc '%ls' manuf '%ls' model '%ls'\n", units[i].UnitId, units[i].PoolType,
               units[i].SensorSubType, units[i].Capabilities, units[i].DeviceInstanceId, units[i].Description, units[i].Manufacturer, units[i].Model);
    }
    if (!strcmp(argv[1], "identify")) {
        DWORD secs = argc > 2 ? (DWORD)atoi(argv[2]) : 20;
        HANDLE t;
        hr = WinBioOpenSession(WINBIO_TYPE_FINGERPRINT, WINBIO_POOL_SYSTEM, WINBIO_FLAG_DEFAULT, NULL, 0, WINBIO_DB_DEFAULT, &Session);
        printf("open session hr=0x%08lx\n", hr);
        if (SUCCEEDED(hr)) {
            t = CreateThread(NULL, 0, IdentifyThread, NULL, 0, NULL);
            if (t && WaitForSingleObject(t, secs * 1000) == WAIT_TIMEOUT) {
                printf("no result after %lu s: WinBioCancel hr=0x%08lx\n", secs, WinBioCancel(Session));
                WaitForSingleObject(t, 10000);
            }
            if (t) CloseHandle(t);
            printf("close session hr=0x%08lx\n", WinBioCloseSession(Session));
        }
    }
    if (units) WinBioFree(units);
    return 0;
}

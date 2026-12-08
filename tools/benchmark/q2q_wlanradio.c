/* q2q_wlanradio (2026-12-08, front gb7): read or set the SOFTWARE radio state of the Wi-Fi interfaces through the native
 * WLAN API, and report the connection state. No SSID, BSSID, profile name or key is printed or touched.
 * usage: q2q_wlanradio.exe get | on | off
 *   get  one JSON line per interface: hardware/software radio state of each PHY, interface state, connected yes/no
 *   on   software radio on for every PHY of every interface (WlanSetInterface wlan_intf_opcode_radio_state), then get
 *   off  software radio off, then get
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wlanapi.h>
#include <stdio.h>
#include <string.h>

static const char *st(DOT11_RADIO_STATE s) { return s == dot11_radio_state_on ? "on" : s == dot11_radio_state_off ? "off" : "unknown"; }

static void dump(HANDLE h, const GUID *g, int idx)
{
    DWORD sz = 0; WLAN_RADIO_STATE *rs = NULL; WLAN_OPCODE_VALUE_TYPE vt;
    DWORD r = WlanQueryInterface(h, g, wlan_intf_opcode_radio_state, NULL, &sz, (PVOID *)&rs, &vt);
    printf("{\"if\":%d,\"radio_query\":%lu", idx, r);
    if (!r && rs) {
        printf(",\"phys\":[");
        for (DWORD i = 0; i < rs->dwNumberOfPhys; i++)
            printf("%s{\"phy\":%lu,\"hw\":\"%s\",\"sw\":\"%s\"}", i ? "," : "", rs->PhyRadioState[i].dwPhyIndex,
                   st(rs->PhyRadioState[i].dot11HardwareRadioState), st(rs->PhyRadioState[i].dot11SoftwareRadioState));
        printf("]");
        WlanFreeMemory(rs);
    }
    WLAN_INTERFACE_STATE *is = NULL;
    r = WlanQueryInterface(h, g, wlan_intf_opcode_interface_state, NULL, &sz, (PVOID *)&is, &vt);
    if (!r && is) { printf(",\"state\":%d", (int)*is); WlanFreeMemory(is); }
    WLAN_CONNECTION_ATTRIBUTES *ca = NULL;
    r = WlanQueryInterface(h, g, wlan_intf_opcode_current_connection, NULL, &sz, (PVOID *)&ca, &vt);
    printf(",\"cc_query\":%lu,\"connected\":%d", r, !r && ca && ca->isState == wlan_interface_state_connected);
    if (!r && ca) {
        printf(",\"auth\":%d,\"signal\":%lu", (int)ca->wlanSecurityAttributes.dot11AuthAlgorithm, ca->wlanAssociationAttributes.wlanSignalQuality);
        WlanFreeMemory(ca);
    }
    printf("}\n");
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: q2q_wlanradio get|on|off\n"); return 2; }
    int set = !strcmp(argv[1], "on") ? 1 : !strcmp(argv[1], "off") ? 0 : -1;
    DWORD ver = 0; HANDLE h = NULL;
    DWORD r = WlanOpenHandle(2, NULL, &ver, &h);
    if (r) { printf("{\"open\":%lu}\n", r); return 3; }
    WLAN_INTERFACE_INFO_LIST *list = NULL;
    r = WlanEnumInterfaces(h, NULL, &list);
    if (r || !list) { printf("{\"enum\":%lu}\n", r); return 4; }
    int rc = 0;
    for (DWORD k = 0; k < list->dwNumberOfItems; k++) {
        GUID *g = &list->InterfaceInfo[k].InterfaceGuid;
        if (set >= 0) {
            DWORD sz = 0; WLAN_RADIO_STATE *rs = NULL; WLAN_OPCODE_VALUE_TYPE vt;
            if (!WlanQueryInterface(h, g, wlan_intf_opcode_radio_state, NULL, &sz, (PVOID *)&rs, &vt) && rs) {
                for (DWORD i = 0; i < rs->dwNumberOfPhys; i++) {
                    WLAN_PHY_RADIO_STATE p = { rs->PhyRadioState[i].dwPhyIndex, set ? dot11_radio_state_on : dot11_radio_state_off,
                                               rs->PhyRadioState[i].dot11HardwareRadioState };
                    DWORD e = WlanSetInterface(h, g, wlan_intf_opcode_radio_state, sizeof(p), &p, NULL);
                    printf("{\"if\":%lu,\"phy\":%lu,\"set\":\"%s\",\"result\":%lu}\n", k, p.dwPhyIndex, set ? "on" : "off", e);
                    if (e) rc = 5;
                }
                WlanFreeMemory(rs);
            }
        }
    }
    if (set >= 0) Sleep(1500);
    for (DWORD k = 0; k < list->dwNumberOfItems; k++) dump(h, &list->InterfaceInfo[k].InterfaceGuid, (int)k);
    WlanFreeMemory(list);
    WlanCloseHandle(h, NULL);
    return rc;
}

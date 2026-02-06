// MAC Address Spoofer for Windows
// Ported from Linux version by ConTronTech
// Requires: Administrator privileges

#include <iostream>
#include <string>
#include <vector>
#include <random>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <algorithm>
#include <fstream>
#include <cstring>

// Windows headers
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <wlanapi.h>
#include <objbase.h>
#include <wtypes.h>
#include <setupapi.h>
#include <devguid.h>
#include <regstr.h>
#include <cfgmgr32.h>
#include <wininet.h>

// Link libraries
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "wlanapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "wininet.lib")

// Forward declarations
class WindowsNotifier;
class NetworkConfig;
class MACChanger;
class AutoSpoofMonitor;
class Menu;

// ============================================================================
// Notification Helper - Uses Windows Toast Notifications
// ============================================================================
class WindowsNotifier {
public:
    static void send(const std::string& title, const std::string& message) {
        // Simple approach: use PowerShell for toast notifications
        std::string escapedTitle = escapeForPowerShell(title);
        std::string escapedMessage = escapeForPowerShell(message);
        
        std::string cmd = "powershell -WindowStyle Hidden -Command \"" 
            "[Windows.UI.Notifications.ToastNotificationManager, Windows.UI.Notifications, ContentType = WindowsRuntime] | Out-Null; "
            "$template = [Windows.UI.Notifications.ToastNotificationManager]::GetTemplateContent([Windows.UI.Notifications.ToastTemplateType]::ToastText02); "
            "$textNodes = $template.GetElementsByTagName('text'); "
            "$textNodes.Item(0).AppendChild($template.CreateTextNode('" + escapedTitle + "')); "
            "$textNodes.Item(1).AppendChild($template.CreateTextNode('" + escapedMessage + "')); "
            "$toast = [Windows.UI.Notifications.ToastNotification]::new($template); "
            "[Windows.UI.Notifications.ToastNotificationManager]::CreateToastNotifier('MAC Spoofer').Show($toast);\"";
        
        // Fire and forget
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        
        if (CreateProcessA(NULL, const_cast<char*>(cmd.c_str()), NULL, NULL, FALSE, 
                          CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }
    }
    
    static void macSpoofed(const std::string& iface, const std::string& newMAC) {
        send("MAC Spoofed", "Interface: " + iface + "\nNew MAC: " + newMAC);
    }
    
    static void internetRestored(const std::string& iface) {
        send("Internet Restored", "Connection active on " + iface);
    }
    
    static void internetLost(const std::string& iface) {
        send("Internet Lost", "No connection on " + iface);
    }
    
    static void wifiConnected(const std::string& ssid) {
        send("WiFi Connected", "Network: " + ssid);
    }
    
    static void wifiDisconnected() {
        send("WiFi Disconnected", "Network connection lost");
    }
    
private:
    static std::string escapeForPowerShell(const std::string& str) {
        std::string result;
        for (char c : str) {
            if (c == '\'' || c == '"' || c == '`' || c == '$') {
                result += '`';
            }
            result += c;
        }
        return result;
    }
};

// ============================================================================
// Network Configuration - Interface Discovery and Status
// ============================================================================
class NetworkConfig {
public:
    struct InterfaceInfo {
        std::string name;           // Friendly name (e.g., "Wi-Fi", "Ethernet")
        std::string description;    // Adapter description
        std::string currentMAC;     // Current MAC address
        std::string guid;           // Adapter GUID for registry operations
        std::string type;           // "wireless" or "ethernet"
        bool isUp;
        bool isConnected;
        DWORD ifIndex;              // Interface index
    };
    
    static std::vector<InterfaceInfo> discoverInterfaces() {
        std::vector<InterfaceInfo> interfaces;
        
        // Get adapter addresses
        ULONG bufferSize = 15000;
        PIP_ADAPTER_ADDRESSES pAddresses = nullptr;
        ULONG outBufLen = bufferSize;
        
        pAddresses = (IP_ADAPTER_ADDRESSES*)malloc(outBufLen);
        if (pAddresses == nullptr) return interfaces;
        
        DWORD dwRetVal = GetAdaptersAddresses(AF_UNSPEC, 
            GAA_FLAG_INCLUDE_PREFIX | GAA_FLAG_INCLUDE_GATEWAYS,
            nullptr, pAddresses, &outBufLen);
        
        if (dwRetVal == ERROR_BUFFER_OVERFLOW) {
            free(pAddresses);
            pAddresses = (IP_ADAPTER_ADDRESSES*)malloc(outBufLen);
            if (pAddresses == nullptr) return interfaces;
            dwRetVal = GetAdaptersAddresses(AF_UNSPEC, 
                GAA_FLAG_INCLUDE_PREFIX | GAA_FLAG_INCLUDE_GATEWAYS,
                nullptr, pAddresses, &outBufLen);
        }
        
        if (dwRetVal == NO_ERROR) {
            PIP_ADAPTER_ADDRESSES pCurrAddresses = pAddresses;
            while (pCurrAddresses) {
                // Skip loopback and non-physical adapters
                if (pCurrAddresses->IfType == IF_TYPE_SOFTWARE_LOOPBACK ||
                    pCurrAddresses->PhysicalAddressLength == 0) {
                    pCurrAddresses = pCurrAddresses->Next;
                    continue;
                }
                
                InterfaceInfo info;
                
                // Convert wide string to narrow
                info.name = wideToNarrow(pCurrAddresses->FriendlyName);
                info.description = wideToNarrow(pCurrAddresses->Description);
                
                // Get GUID (adapter name is actually the GUID in format {xxx-xxx-xxx})
                info.guid = pCurrAddresses->AdapterName;
                
                // Format MAC address
                info.currentMAC = formatMAC(pCurrAddresses->PhysicalAddress, 
                                           pCurrAddresses->PhysicalAddressLength);
                
                // Determine type
                info.type = (pCurrAddresses->IfType == IF_TYPE_IEEE80211) ? "wireless" : "ethernet";
                
                // Check status
                info.isUp = (pCurrAddresses->OperStatus == IfOperStatusUp);
                info.isConnected = info.isUp && (pCurrAddresses->FirstUnicastAddress != nullptr);
                
                info.ifIndex = pCurrAddresses->IfIndex;
                
                interfaces.push_back(info);
                pCurrAddresses = pCurrAddresses->Next;
            }
        }
        
        if (pAddresses) free(pAddresses);
        return interfaces;
    }
    
    static bool isWiFiConnected(const std::string& guid) {
        HANDLE hClient = nullptr;
        DWORD negotiatedVersion;
        DWORD dwResult = WlanOpenHandle(2, nullptr, &negotiatedVersion, &hClient);
        if (dwResult != ERROR_SUCCESS) return false;
        
        PWLAN_INTERFACE_INFO_LIST pIfList = nullptr;
        dwResult = WlanEnumInterfaces(hClient, nullptr, &pIfList);
        
        bool connected = false;
        if (dwResult == ERROR_SUCCESS && pIfList != nullptr) {
            for (DWORD i = 0; i < pIfList->dwNumberOfItems; i++) {
                if (pIfList->InterfaceInfo[i].isState == wlan_interface_state_connected) {
                    connected = true;
                    break;
                }
            }
            WlanFreeMemory(pIfList);
        }
        
        WlanCloseHandle(hClient, nullptr);
        return connected;
    }
    
    static std::string getSSID(const std::string& guid = "") {
        HANDLE hClient = nullptr;
        DWORD negotiatedVersion;
        DWORD dwResult = WlanOpenHandle(2, nullptr, &negotiatedVersion, &hClient);
        if (dwResult != ERROR_SUCCESS) return "Unknown";
        
        PWLAN_INTERFACE_INFO_LIST pIfList = nullptr;
        dwResult = WlanEnumInterfaces(hClient, nullptr, &pIfList);
        
        std::string ssid = "Not Connected";
        
        if (dwResult == ERROR_SUCCESS && pIfList != nullptr) {
            for (DWORD i = 0; i < pIfList->dwNumberOfItems; i++) {
                PWLAN_CONNECTION_ATTRIBUTES pConnectInfo = nullptr;
                DWORD connectInfoSize = sizeof(WLAN_CONNECTION_ATTRIBUTES);
                WLAN_OPCODE_VALUE_TYPE opCode = wlan_opcode_value_type_invalid;
                
                dwResult = WlanQueryInterface(hClient, 
                    &pIfList->InterfaceInfo[i].InterfaceGuid,
                    wlan_intf_opcode_current_connection, nullptr,
                    &connectInfoSize, (PVOID*)&pConnectInfo, &opCode);
                
                if (dwResult == ERROR_SUCCESS && pConnectInfo != nullptr) {
                    if (pConnectInfo->wlanAssociationAttributes.dot11Ssid.uSSIDLength > 0) {
                        ssid = std::string(
                            (char*)pConnectInfo->wlanAssociationAttributes.dot11Ssid.ucSSID,
                            pConnectInfo->wlanAssociationAttributes.dot11Ssid.uSSIDLength);
                    }
                    WlanFreeMemory(pConnectInfo);
                    break;
                }
            }
            WlanFreeMemory(pIfList);
        }
        
        WlanCloseHandle(hClient, nullptr);
        return ssid;
    }
    
    static bool hasInternetConnection() {
        DWORD flags;
        return InternetGetConnectedState(&flags, 0) && 
               InternetCheckConnectionA("http://www.google.com", FLAG_ICC_FORCE_CONNECTION, 0);
    }
    
private:
    static std::string wideToNarrow(const wchar_t* wide) {
        if (!wide) return "";
        int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
        std::string result(size - 1, 0);
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, &result[0], size, nullptr, nullptr);
        return result;
    }
    
    static std::string formatMAC(BYTE* addr, DWORD len) {
        if (len < 6) return "00:00:00:00:00:00";
        std::stringstream ss;
        ss << std::hex << std::setfill('0');
        for (DWORD i = 0; i < len && i < 6; i++) {
            if (i > 0) ss << ":";
            ss << std::setw(2) << (int)addr[i];
        }
        return ss.str();
    }
};

// ============================================================================
// MAC Changer - Windows Implementation
// ============================================================================
class MACChanger {
private:
    std::string interfaceName;
    std::string interfaceGUID;
    std::string newMAC;
    
    std::string generateRandomMAC() {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> dis(0, 255);
        
        std::stringstream ss;
        // First byte: set locally administered bit (0x02), clear multicast bit (0xFE)
        int firstByte = (dis(gen) & 0xFE) | 0x02;
        ss << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << firstByte;
        
        for (int i = 1; i < 6; i++) {
            ss << std::setw(2) << dis(gen);
        }
        
        return ss.str();  // Returns as XXXXXXXXXXXX (no separators for registry)
    }
    
    std::string formatMACForRegistry(const std::string& mac) {
        // Remove colons/dashes if present, uppercase
        std::string result;
        for (char c : mac) {
            if (c != ':' && c != '-') {
                result += toupper(c);
            }
        }
        return result;
    }
    
    std::string formatMACForDisplay(const std::string& mac) {
        std::string clean = formatMACForRegistry(mac);
        std::stringstream ss;
        for (size_t i = 0; i < clean.length() && i < 12; i += 2) {
            if (i > 0) ss << ":";
            ss << clean.substr(i, 2);
        }
        return ss.str();
    }
    
    bool isValidMAC(const std::string& mac) {
        std::string clean = formatMACForRegistry(mac);
        if (clean.length() != 12) return false;
        for (char c : clean) {
            if (!isxdigit(c)) return false;
        }
        return true;
    }
    
    bool setMACInRegistry(const std::string& mac) {
        // Registry path for network adapters
        std::string regPath = "SYSTEM\\CurrentControlSet\\Control\\Class\\"
                              "{4D36E972-E325-11CE-BFC1-08002BE10318}";
        
        HKEY hKey;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, 
                         KEY_READ | KEY_ENUMERATE_SUB_KEYS, &hKey) != ERROR_SUCCESS) {
            std::cerr << "[!] Failed to open registry key" << std::endl;
            return false;
        }
        
        char subKeyName[256];
        DWORD subKeyLen;
        DWORD index = 0;
        bool found = false;
        
        // Find the adapter subkey by matching NetCfgInstanceId
        while (true) {
            subKeyLen = sizeof(subKeyName);
            if (RegEnumKeyExA(hKey, index++, subKeyName, &subKeyLen, 
                             nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                break;
            }
            
            // Skip non-numeric keys
            if (!isdigit(subKeyName[0])) continue;
            
            std::string subPath = regPath + "\\" + subKeyName;
            HKEY hSubKey;
            
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, subPath.c_str(), 0, 
                             KEY_READ | KEY_WRITE, &hSubKey) == ERROR_SUCCESS) {
                
                char netCfgId[256];
                DWORD netCfgIdLen = sizeof(netCfgId);
                DWORD type;
                
                if (RegQueryValueExA(hSubKey, "NetCfgInstanceId", nullptr, &type,
                                    (LPBYTE)netCfgId, &netCfgIdLen) == ERROR_SUCCESS) {
                    
                    if (interfaceGUID == netCfgId) {
                        // Found it! Set the MAC address
                        std::string cleanMAC = formatMACForRegistry(mac);
                        
                        if (RegSetValueExA(hSubKey, "NetworkAddress", 0, REG_SZ,
                                          (const BYTE*)cleanMAC.c_str(), 
                                          (DWORD)(cleanMAC.length() + 1)) == ERROR_SUCCESS) {
                            found = true;
                            std::cout << "[*] MAC address set in registry" << std::endl;
                        } else {
                            std::cerr << "[!] Failed to set registry value" << std::endl;
                        }
                        
                        RegCloseKey(hSubKey);
                        break;
                    }
                }
                
                RegCloseKey(hSubKey);
            }
        }
        
        RegCloseKey(hKey);
        return found;
    }
    
    bool restartAdapter() {
        std::cout << "[*] Restarting network adapter..." << std::endl;
        
        // Use netsh to disable/enable the adapter
        std::string disableCmd = "netsh interface set interface \"" + interfaceName + "\" disabled";
        std::string enableCmd = "netsh interface set interface \"" + interfaceName + "\" enabled";
        
        std::cout << "[*] Disabling adapter..." << std::endl;
        int result = system(disableCmd.c_str());
        if (result != 0) {
            std::cerr << "[!] Warning: Failed to disable adapter via netsh" << std::endl;
            // Try alternative method using DevCon if available
            return restartAdapterViaPnP();
        }
        
        std::this_thread::sleep_for(std::chrono::seconds(2));
        
        std::cout << "[*] Enabling adapter..." << std::endl;
        result = system(enableCmd.c_str());
        if (result != 0) {
            std::cerr << "[!] Warning: Failed to enable adapter via netsh" << std::endl;
            return restartAdapterViaPnP();
        }
        
        return true;
    }
    
    bool restartAdapterViaPnP() {
        // Alternative: Use SetupAPI to disable/enable
        HDEVINFO hDevInfo = SetupDiGetClassDevs(&GUID_DEVCLASS_NET, nullptr, nullptr, 
                                                  DIGCF_PRESENT);
        if (hDevInfo == INVALID_HANDLE_VALUE) return false;
        
        SP_DEVINFO_DATA devInfoData;
        devInfoData.cbSize = sizeof(SP_DEVINFO_DATA);
        
        DWORD index = 0;
        while (SetupDiEnumDeviceInfo(hDevInfo, index++, &devInfoData)) {
            char friendlyName[256];
            if (SetupDiGetDeviceRegistryPropertyA(hDevInfo, &devInfoData, 
                    SPDRP_FRIENDLYNAME, nullptr, (PBYTE)friendlyName, 
                    sizeof(friendlyName), nullptr)) {
                
                if (interfaceName == friendlyName) {
                    // Disable
                    SP_PROPCHANGE_PARAMS params;
                    params.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
                    params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
                    params.StateChange = DICS_DISABLE;
                    params.Scope = DICS_FLAG_CONFIGSPECIFIC;
                    params.HwProfile = 0;
                    
                    SetupDiSetClassInstallParamsA(hDevInfo, &devInfoData, 
                        &params.ClassInstallHeader, sizeof(params));
                    SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, hDevInfo, &devInfoData);
                    
                    std::this_thread::sleep_for(std::chrono::seconds(2));
                    
                    // Enable
                    params.StateChange = DICS_ENABLE;
                    SetupDiSetClassInstallParamsA(hDevInfo, &devInfoData, 
                        &params.ClassInstallHeader, sizeof(params));
                    SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, hDevInfo, &devInfoData);
                    
                    SetupDiDestroyDeviceInfoList(hDevInfo);
                    return true;
                }
            }
        }
        
        SetupDiDestroyDeviceInfoList(hDevInfo);
        return false;
    }
    
public:
    MACChanger(const std::string& name, const std::string& guid) 
        : interfaceName(name), interfaceGUID(guid) {}
    
    static bool checkAdmin() {
        BOOL isAdmin = FALSE;
        PSID adminGroup = nullptr;
        SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
        
        if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                      DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, 
                                      &adminGroup)) {
            CheckTokenMembership(nullptr, adminGroup, &isAdmin);
            FreeSid(adminGroup);
        }
        
        if (!isAdmin) {
            std::cerr << "[!] Error: This program must be run as Administrator" << std::endl;
            std::cerr << "    Right-click and select 'Run as administrator'" << std::endl;
            return false;
        }
        return true;
    }
    
    std::string getCurrentMAC() {
        auto interfaces = NetworkConfig::discoverInterfaces();
        for (const auto& iface : interfaces) {
            if (iface.guid == interfaceGUID) {
                return iface.currentMAC;
            }
        }
        return "Unknown";
    }
    
    void showCurrentMAC() {
        std::cout << "\n[*] Current MAC address: " << getCurrentMAC() << std::endl;
    }
    
    bool changeMAC(const std::string& mac = "") {
        if (mac.empty()) {
            newMAC = generateRandomMAC();
            std::cout << "[*] Generated random MAC: " << formatMACForDisplay(newMAC) << std::endl;
        } else {
            if (!isValidMAC(mac)) {
                std::cerr << "[!] Error: Invalid MAC address format" << std::endl;
                return false;
            }
            newMAC = formatMACForRegistry(mac);
        }
        
        std::cout << "\n[1] Setting MAC address in registry..." << std::endl;
        if (!setMACInRegistry(newMAC)) {
            std::cerr << "[!] Error: Failed to set MAC in registry" << std::endl;
            return false;
        }
        
        std::cout << "[2] Restarting network adapter..." << std::endl;
        if (!restartAdapter()) {
            std::cerr << "[!] Warning: Adapter restart may have failed" << std::endl;
            std::cerr << "[*] You may need to manually disable/enable the adapter" << std::endl;
        }
        
        std::this_thread::sleep_for(std::chrono::seconds(3));
        
        std::cout << "\n[OK] MAC address changed successfully!" << std::endl;
        std::cout << "[*] New MAC: " << formatMACForDisplay(newMAC) << std::endl;
        return true;
    }
    
    std::string getNewMAC() {
        return formatMACForDisplay(newMAC);
    }
};

// ============================================================================
// Auto-Spoof Monitor - Continuous Monitoring Mode
// ============================================================================
class AutoSpoofMonitor {
private:
    std::string targetInterface;
    std::string targetGUID;
    std::string targetSSID;
    int checkInterval;
    bool isRunning;
    std::string originalMAC;
    bool lockToNetwork;
    bool enableNotifications;
    
public:
    AutoSpoofMonitor(const std::string& iface, const std::string& guid,
                     const std::string& ssid = "", int interval = 5, bool notifications = true) 
        : targetInterface(iface), targetGUID(guid), targetSSID(ssid), 
          checkInterval(interval), isRunning(false), enableNotifications(notifications) {
        
        MACChanger changer(iface, guid);
        originalMAC = changer.getCurrentMAC();
        lockToNetwork = !ssid.empty();
    }
    
    void start() {
        isRunning = true;
        
        std::cout << "\n+============================================================+" << std::endl;
        std::cout << "|        AUTO-SPOOF MONITOR STARTED                          |" << std::endl;
        std::cout << "+============================================================+" << std::endl;
        std::cout << "\n[*] Monitoring interface: " << targetInterface << std::endl;
        std::cout << "[*] Original MAC: " << originalMAC << std::endl;
        std::cout << "[*] Check interval: " << checkInterval << " seconds" << std::endl;
        
        if (lockToNetwork) {
            std::cout << "[*] LOCKED to target network: \"" << targetSSID << "\"" << std::endl;
            std::cout << "[*] Spoofing will ONLY occur on this network" << std::endl;
        } else {
            std::cout << "[*] Monitor mode: ANY network" << std::endl;
        }
        
        std::cout << "\n[i] Conditions for auto-spoof:" << std::endl;
        std::cout << "    1. WiFi is connected to " << (lockToNetwork ? "TARGET SSID" : "an SSID") << std::endl;
        std::cout << "    2. No internet connection detected" << std::endl;
        std::cout << "\n[*] Press Ctrl+C to stop monitoring" << std::endl;
        std::cout << "[*] Monitoring silently... (only events will be logged)\n" << std::endl;
        std::cout << "------------------------------------------------------------" << std::endl;
        
        if (enableNotifications) {
            std::string msg = "Monitoring " + targetInterface;
            if (lockToNetwork) {
                msg += ", Locked to: " + targetSSID;
            }
            WindowsNotifier::send("MAC Auto-Spoof Started", msg);
        }
        
        bool lastSpoofed = false;
        bool lastHadInternet = true;
        bool lastWifiConnected = false;
        std::string lastSeenSSID = "";
        bool lastOnTargetNetwork = true;
        
        while (isRunning) {
            bool wifiConnected = NetworkConfig::isWiFiConnected(targetGUID);
            std::string currentSSID = NetworkConfig::getSSID(targetGUID);
            
            // Check for WiFi connection state changes
            if (wifiConnected != lastWifiConnected) {
                auto now = std::chrono::system_clock::now();
                std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                char timeStr[64];
                ctime_s(timeStr, sizeof(timeStr), &now_time);
                timeStr[strlen(timeStr) - 1] = '\0';  // Remove newline
                
                std::cout << "\n[" << timeStr << "]" << std::endl;
                if (wifiConnected) {
                    std::cout << "  [WIFI] WiFi CONNECTED (SSID: " << currentSSID << ")" << std::endl;
                    if (enableNotifications) WindowsNotifier::wifiConnected(currentSSID);
                } else {
                    std::cout << "  [WIFI] WiFi DISCONNECTED" << std::endl;
                    if (enableNotifications) WindowsNotifier::wifiDisconnected();
                }
                std::cout << "------------------------------------------------------------" << std::endl;
                lastWifiConnected = wifiConnected;
                lastSeenSSID = currentSSID;
            }
            
            // Check for SSID changes
            if (wifiConnected && !lastSeenSSID.empty() && lastSeenSSID != currentSSID) {
                auto now = std::chrono::system_clock::now();
                std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                char timeStr[64];
                ctime_s(timeStr, sizeof(timeStr), &now_time);
                timeStr[strlen(timeStr) - 1] = '\0';
                
                std::cout << "\n[" << timeStr << "]" << std::endl;
                std::cout << "  [CHANGE] Network changed: " << lastSeenSSID << " -> " << currentSSID << std::endl;
                std::cout << "------------------------------------------------------------" << std::endl;
                lastSeenSSID = currentSSID;
            }
            
            // Check if on target network (if locked)
            bool onTargetNetwork = true;
            if (lockToNetwork) {
                onTargetNetwork = (currentSSID == targetSSID);
                
                if (wifiConnected && onTargetNetwork != lastOnTargetNetwork) {
                    auto now = std::chrono::system_clock::now();
                    std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                    char timeStr[64];
                    ctime_s(timeStr, sizeof(timeStr), &now_time);
                    timeStr[strlen(timeStr) - 1] = '\0';
                    
                    std::cout << "\n[" << timeStr << "]" << std::endl;
                    if (onTargetNetwork) {
                        std::cout << "  [OK] On target network \"" << targetSSID << "\"" << std::endl;
                    } else {
                        std::cout << "  [LOCK] Not on target network (Target: \"" << targetSSID << "\")" << std::endl;
                        std::cout << "  -> Spoofing PAUSED" << std::endl;
                    }
                    std::cout << "------------------------------------------------------------" << std::endl;
                    lastOnTargetNetwork = onTargetNetwork;
                }
                
                if (wifiConnected && !onTargetNetwork) {
                    lastSpoofed = false;
                    std::this_thread::sleep_for(std::chrono::seconds(checkInterval));
                    continue;
                }
            }
            
            // Main monitoring logic
            if (wifiConnected && onTargetNetwork) {
                bool hasInternet = NetworkConfig::hasInternetConnection();
                
                // Check for internet state changes
                if (hasInternet != lastHadInternet) {
                    auto now = std::chrono::system_clock::now();
                    std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                    char timeStr[64];
                    ctime_s(timeStr, sizeof(timeStr), &now_time);
                    timeStr[strlen(timeStr) - 1] = '\0';
                    
                    std::cout << "\n[" << timeStr << "]" << std::endl;
                    if (hasInternet) {
                        std::cout << "  [OK] Internet RESTORED" << std::endl;
                        if (enableNotifications) WindowsNotifier::internetRestored(targetInterface);
                    } else {
                        std::cout << "  [X] Internet LOST" << std::endl;
                        if (enableNotifications) WindowsNotifier::internetLost(targetInterface);
                    }
                    std::cout << "------------------------------------------------------------" << std::endl;
                    lastHadInternet = hasInternet;
                }
                
                // Trigger spoof if needed
                if (!hasInternet) {
                    if (!lastSpoofed) {
                        auto now = std::chrono::system_clock::now();
                        std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                        char timeStr[64];
                        ctime_s(timeStr, sizeof(timeStr), &now_time);
                        timeStr[strlen(timeStr) - 1] = '\0';
                        
                        std::cout << "\n[" << timeStr << "]" << std::endl;
                        std::cout << "  [!] WiFi connected but NO INTERNET detected!" << std::endl;
                        std::cout << "  -> Initiating MAC address spoof..." << std::endl;
                        
                        MACChanger changer(targetInterface, targetGUID);
                        if (changer.changeMAC()) {
                            std::cout << "  [OK] MAC spoofed successfully" << std::endl;
                            std::string newMAC = changer.getNewMAC();
                            std::cout << "  -> New MAC: " << newMAC << std::endl;
                            if (enableNotifications) WindowsNotifier::macSpoofed(targetInterface, newMAC);
                            lastSpoofed = true;
                            
                            std::cout << "  -> Waiting 10 seconds for network to reconnect..." << std::endl;
                            std::cout << "------------------------------------------------------------" << std::endl;
                            std::this_thread::sleep_for(std::chrono::seconds(10));
                        } else {
                            std::cout << "  [X] Failed to spoof MAC" << std::endl;
                            std::cout << "------------------------------------------------------------" << std::endl;
                        }
                    }
                } else {
                    if (lastSpoofed) {
                        lastSpoofed = false;
                    }
                }
            } else if (!wifiConnected) {
                lastSpoofed = false;
                lastHadInternet = true;
            }
            
            std::this_thread::sleep_for(std::chrono::seconds(checkInterval));
        }
    }
    
    void stop() {
        isRunning = false;
    }
};

// ============================================================================
// Interactive Menu System
// ============================================================================
class Menu {
public:
    static void clearScreen() {
        system("cls");
    }
    
    static void printBanner() {
        std::cout << "+============================================+" << std::endl;
        std::cout << "|     MAC Address Auto-Spoofer v2.0          |" << std::endl;
        std::cout << "|        Windows Edition                     |" << std::endl;
        std::cout << "|   Automatic Network Detection & Spoofing   |" << std::endl;
        std::cout << "+============================================+" << std::endl;
        std::cout << std::endl;
    }
    
    static int mainMenu() {
        std::cout << "Main Menu:" << std::endl;
        std::cout << "--------------------------------------------" << std::endl;
        std::cout << "[1] Manual MAC Change (One-time)" << std::endl;
        std::cout << "[2] Auto-Spoof Mode (Continuous Monitoring)" << std::endl;
        std::cout << "[0] Exit" << std::endl;
        std::cout << std::endl;
        
        int choice;
        while (true) {
            std::cout << "Select mode (0-2): ";
            std::cin >> choice;
            
            if (std::cin.fail()) {
                std::cin.clear();
                std::cin.ignore(10000, '\n');
                continue;
            }
            
            if (choice >= 0 && choice <= 2) {
                return choice;
            }
        }
    }
    
    static int selectInterface(const std::vector<NetworkConfig::InterfaceInfo>& interfaces) {
        std::cout << "\nAvailable Network Interfaces:" << std::endl;
        std::cout << "--------------------------------------------------------------------" << std::endl;
        
        for (size_t i = 0; i < interfaces.size(); i++) {
            const auto& iface = interfaces[i];
            std::cout << "[" << (i + 1) << "] " << std::left << std::setw(20) << iface.name;
            std::cout << " | Type: " << std::setw(10) << iface.type;
            std::cout << " | MAC: " << iface.currentMAC;
            std::cout << " | " << (iface.isUp ? "UP" : "DOWN");
            std::cout << std::endl;
            std::cout << "    " << iface.description << std::endl;
        }
        
        std::cout << "--------------------------------------------------------------------" << std::endl;
        std::cout << "[0] Back" << std::endl;
        std::cout << std::endl;
        
        int choice;
        while (true) {
            std::cout << "Select interface (0-" << interfaces.size() << "): ";
            std::cin >> choice;
            
            if (std::cin.fail()) {
                std::cin.clear();
                std::cin.ignore(10000, '\n');
                continue;
            }
            
            if (choice >= 0 && choice <= static_cast<int>(interfaces.size())) {
                return choice;
            }
        }
    }
    
    static int selectNetworkLockMode() {
        std::cout << "\nAuto-Spoof Network Mode:" << std::endl;
        std::cout << "--------------------------------------------" << std::endl;
        std::cout << "[1] Monitor ANY network (spoof on any WiFi)" << std::endl;
        std::cout << "[2] LOCK to specific target network" << std::endl;
        std::cout << "[0] Cancel" << std::endl;
        std::cout << std::endl;
        
        int choice;
        while (true) {
            std::cout << "Select mode (0-2): ";
            std::cin >> choice;
            
            if (std::cin.fail()) {
                std::cin.clear();
                std::cin.ignore(10000, '\n');
                continue;
            }
            
            if (choice >= 0 && choice <= 2) {
                return choice;
            }
        }
    }
    
    static std::string getTargetSSID(const std::string& currentSSID) {
        std::cout << "\nTarget Network Selection:" << std::endl;
        std::cout << "--------------------------------------------" << std::endl;
        
        if (!currentSSID.empty() && currentSSID != "Not Connected") {
            std::cout << "[1] Use current network: \"" << currentSSID << "\"" << std::endl;
            std::cout << "[2] Enter different SSID manually" << std::endl;
            std::cout << "[0] Cancel" << std::endl;
            std::cout << std::endl;
            
            int choice;
            while (true) {
                std::cout << "Select option (0-2): ";
                std::cin >> choice;
                
                if (std::cin.fail()) {
                    std::cin.clear();
                    std::cin.ignore(10000, '\n');
                    continue;
                }
                
                if (choice == 0) return "";
                if (choice == 1) return currentSSID;
                if (choice == 2) break;
            }
        }
        
        std::cout << "\nEnter target SSID: ";
        std::cin.ignore();
        std::string ssid;
        std::getline(std::cin, ssid);
        return ssid;
    }
    
    static bool confirm(const std::string& message) {
        std::cout << "\n" << message << " (y/n): ";
        char choice;
        std::cin >> choice;
        return (choice == 'y' || choice == 'Y');
    }
};

// ============================================================================
// Usage Help
// ============================================================================
void printUsage(const char* progName) {
    std::cout << "Usage: " << progName << " [OPTIONS]" << std::endl;
    std::cout << "\nModes:" << std::endl;
    std::cout << "  -i, --interactive          Interactive menu mode (default)" << std::endl;
    std::cout << "  -a, --auto <interface>     Auto-spoof mode" << std::endl;
    std::cout << "  -m, --manual <interface>   Manual one-time MAC change" << std::endl;
    std::cout << "\nOptions:" << std::endl;
    std::cout << "  -s, --ssid <ssid>          Lock to specific SSID (auto mode only)" << std::endl;
    std::cout << "  -t, --interval <seconds>   Check interval (default: 5)" << std::endl;
    std::cout << "  -n, --no-notifications     Disable desktop notifications" << std::endl;
    std::cout << "  -q, --quiet                Quiet mode (minimal output)" << std::endl;
    std::cout << "  -l, --list                 List available interfaces and exit" << std::endl;
    std::cout << "  -h, --help                 Show this help message" << std::endl;
    std::cout << "\nExamples:" << std::endl;
    std::cout << "  " << progName << "                           # Interactive mode" << std::endl;
    std::cout << "  " << progName << " -l                        # List interfaces" << std::endl;
    std::cout << "  " << progName << " -a \"Wi-Fi\"                # Auto-spoof any network" << std::endl;
    std::cout << "  " << progName << " -a \"Wi-Fi\" -s \"CoffeeShop\" # Auto-spoof specific SSID" << std::endl;
    std::cout << "  " << progName << " -m \"Wi-Fi\"                # Manual one-time change" << std::endl;
    std::cout << "  " << progName << " -a \"Wi-Fi\" -t 10 -n       # 10s interval, no notifications" << std::endl;
    std::cout << "\nNotes:" << std::endl;
    std::cout << "  - Must be run as Administrator" << std::endl;
    std::cout << "  - Interface names are case-sensitive (e.g., \"Wi-Fi\", \"Ethernet\")" << std::endl;
    std::cout << "  - Use -l to see available interface names" << std::endl;
}

// ============================================================================
// Main Entry Point
// ============================================================================
int main(int argc, char* argv[]) {
    // Parse command line arguments
    std::string mode = "interactive";
    std::string interface = "";
    std::string targetSSID = "";
    int interval = 5;
    bool notifications = true;
    bool quiet = false;
    bool listOnly = false;
    
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "-l" || arg == "--list") {
            listOnly = true;
        } else if (arg == "-i" || arg == "--interactive") {
            mode = "interactive";
        } else if (arg == "-a" || arg == "--auto") {
            mode = "auto";
            if (i + 1 < argc) {
                interface = argv[++i];
            } else {
                std::cerr << "Error: --auto requires an interface argument" << std::endl;
                return 1;
            }
        } else if (arg == "-m" || arg == "--manual") {
            mode = "manual";
            if (i + 1 < argc) {
                interface = argv[++i];
            } else {
                std::cerr << "Error: --manual requires an interface argument" << std::endl;
                return 1;
            }
        } else if (arg == "-s" || arg == "--ssid") {
            if (i + 1 < argc) {
                targetSSID = argv[++i];
            } else {
                std::cerr << "Error: --ssid requires an SSID argument" << std::endl;
                return 1;
            }
        } else if (arg == "-t" || arg == "--interval") {
            if (i + 1 < argc) {
                interval = std::atoi(argv[++i]);
                if (interval < 1) {
                    std::cerr << "Error: interval must be at least 1 second" << std::endl;
                    return 1;
                }
            } else {
                std::cerr << "Error: --interval requires a number" << std::endl;
                return 1;
            }
        } else if (arg == "-n" || arg == "--no-notifications") {
            notifications = false;
        } else if (arg == "-q" || arg == "--quiet") {
            quiet = true;
        } else {
            std::cerr << "Unknown option: " << arg << std::endl;
            printUsage(argv[0]);
            return 1;
        }
    }
    
    // Check admin privileges
    if (!MACChanger::checkAdmin()) {
        return 1;
    }
    
    // Get interfaces
    auto interfaces = NetworkConfig::discoverInterfaces();
    
    if (interfaces.empty()) {
        std::cerr << "[!] No network interfaces found" << std::endl;
        return 1;
    }
    
    // List mode
    if (listOnly) {
        std::cout << "\nAvailable Network Interfaces:" << std::endl;
        std::cout << "--------------------------------------------------------------------" << std::endl;
        for (const auto& iface : interfaces) {
            std::cout << "Name: " << iface.name << std::endl;
            std::cout << "  Description: " << iface.description << std::endl;
            std::cout << "  Type: " << iface.type << std::endl;
            std::cout << "  MAC: " << iface.currentMAC << std::endl;
            std::cout << "  Status: " << (iface.isUp ? "UP" : "DOWN") << std::endl;
            std::cout << "  GUID: " << iface.guid << std::endl;
            std::cout << std::endl;
        }
        return 0;
    }
    
    // Find interface by name for CLI modes
    std::string interfaceGUID = "";
    if (!interface.empty()) {
        for (const auto& iface : interfaces) {
            if (iface.name == interface) {
                interfaceGUID = iface.guid;
                break;
            }
        }
        if (interfaceGUID.empty()) {
            std::cerr << "[!] Interface not found: " << interface << std::endl;
            std::cerr << "[*] Use -l to list available interfaces" << std::endl;
            return 1;
        }
    }
    
    // Manual mode
    if (mode == "manual") {
        if (!quiet) {
            Menu::clearScreen();
            Menu::printBanner();
            std::cout << "[*] Manual MAC Change Mode" << std::endl;
            std::cout << "[*] Interface: " << interface << std::endl;
        }
        
        MACChanger changer(interface, interfaceGUID);
        if (changer.changeMAC()) {
            if (!quiet) {
                changer.showCurrentMAC();
                std::cout << "\n[OK] MAC changed successfully" << std::endl;
            }
            return 0;
        } else {
            std::cerr << "[!] Failed to change MAC" << std::endl;
            return 1;
        }
    }
    
    // Auto mode
    if (mode == "auto") {
        if (!quiet) {
            Menu::clearScreen();
            Menu::printBanner();
            std::cout << "[*] Auto-Spoof Mode" << std::endl;
            std::cout << "[*] Interface: " << interface << std::endl;
            if (!targetSSID.empty()) {
                std::cout << "[*] LOCKED to SSID: \"" << targetSSID << "\"" << std::endl;
            }
            std::cout << "[*] Interval: " << interval << " seconds" << std::endl;
            std::cout << "[*] Notifications: " << (notifications ? "Enabled" : "Disabled") << std::endl;
        }
        
        AutoSpoofMonitor monitor(interface, interfaceGUID, targetSSID, interval, notifications);
        monitor.start();
        return 0;
    }
    
    // Interactive mode
    Menu::clearScreen();
    Menu::printBanner();
    
    while (true) {
        int menuChoice = Menu::mainMenu();
        
        if (menuChoice == 0) {
            std::cout << "\nExiting. Goodbye!" << std::endl;
            return 0;
        }
        
        int ifaceChoice = Menu::selectInterface(interfaces);
        
        if (ifaceChoice == 0) {
            Menu::clearScreen();
            Menu::printBanner();
            continue;
        }
        
        const auto& selectedIface = interfaces[ifaceChoice - 1];
        
        if (menuChoice == 1) {
            // Manual mode
            std::cout << "\n[*] Manual MAC Change Mode" << std::endl;
            std::cout << "[*] Interface: " << selectedIface.name << std::endl;
            
            MACChanger changer(selectedIface.name, selectedIface.guid);
            if (changer.changeMAC()) {
                changer.showCurrentMAC();
                std::cout << "\n[i] MAC changed successfully" << std::endl;
            }
            
            if (!Menu::confirm("\nReturn to main menu?")) {
                return 0;
            }
            
        } else if (menuChoice == 2) {
            // Auto mode
            if (selectedIface.type != "wireless") {
                std::cout << "\n[!] Warning: Auto-spoof works best with wireless interfaces" << std::endl;
                if (!Menu::confirm("Continue anyway?")) {
                    continue;
                }
            }
            
            int lockMode = Menu::selectNetworkLockMode();
            
            if (lockMode == 0) {
                continue;
            }
            
            std::string ssid = "";
            if (lockMode == 2) {
                std::string currentSSID = NetworkConfig::getSSID(selectedIface.guid);
                ssid = Menu::getTargetSSID(currentSSID);
                
                if (ssid.empty()) {
                    std::cout << "\n[!] No target SSID provided, cancelling..." << std::endl;
                    continue;
                }
                
                std::cout << "\n[*] Target network locked: \"" << ssid << "\"" << std::endl;
            }
            
            std::cout << "\n[*] Starting Auto-Spoof Monitor for " << selectedIface.name << std::endl;
            std::cout << "[*] This will monitor WiFi connection and internet status" << std::endl;
            std::cout << "[*] MAC will be spoofed automatically when:" << std::endl;
            
            if (lockMode == 1) {
                std::cout << "    - WiFi is connected to ANY network AND" << std::endl;
            } else {
                std::cout << "    - WiFi is connected to \"" << ssid << "\" AND" << std::endl;
            }
            std::cout << "    - No internet connection is detected" << std::endl;
            
            if (lockMode == 2) {
                std::cout << "\n[i] If you connect to a different network, spoofing will PAUSE" << std::endl;
            }
            
            if (!Menu::confirm("\nStart monitoring?")) {
                continue;
            }
            
            AutoSpoofMonitor monitor(selectedIface.name, selectedIface.guid, ssid, 5, true);
            monitor.start();
        }
        
        Menu::clearScreen();
        Menu::printBanner();
    }
    
    return 0;
}

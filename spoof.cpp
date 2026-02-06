#include <iostream>
#include <string>
#include <cstdlib>
#include <random>
#include <sstream>
#include <iomanip>
#include <unistd.h>
#include <vector>
#include <fstream>
#include <cstring>
#include <chrono>
#include <thread>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>

// Notification helper class - uses external notify binary
class Notifier {
private:
    static std::string getNotifierPath() {
        // Try current directory first
        if (system("test -f ./notify 2>/dev/null") == 0) {
            return "./notify";
        }
        // Try in spoof directory (same as executable)
        if (system("test -f ./spoof/notify 2>/dev/null") == 0) {
            return "./spoof/notify";
        }
        // Try absolute path based on executable location
        char buffer[1024];
        ssize_t len = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
        if (len != -1) {
            buffer[len] = '\0';
            std::string exePath(buffer);
            size_t lastSlash = exePath.find_last_of('/');
            if (lastSlash != std::string::npos) {
                std::string dirPath = exePath.substr(0, lastSlash);
                std::string notifyPath = dirPath + "/notify";
                std::string checkCmd = "test -f " + notifyPath + " 2>/dev/null";
                if (system(checkCmd.c_str()) == 0) {
                    return notifyPath;
                }
            }
        }
        // Fallback - not found
        return "";
    }

    static void sendViaNotifier(const std::string& message) {
        std::string notifier = getNotifierPath();
        
        if (!notifier.empty()) {
            // Use notify - need to run as original user if running as sudo
            const char* sudo_user = std::getenv("SUDO_USER");
            std::string cmd;
            
            if (sudo_user != nullptr && geteuid() == 0) {
                // Running as root - execute as original user
                cmd = "sudo -u " + std::string(sudo_user) + 
                      " DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$(id -u " + 
                      std::string(sudo_user) + ")/bus " + notifier + " \"" + message + "\" 2>&1 &";
            } else {
                // Running as regular user
                cmd = notifier + " \"" + message + "\" 2>&1 &";
            }
            
            #pragma GCC diagnostic push
            #pragma GCC diagnostic ignored "-Wunused-result"
            system(cmd.c_str());
            #pragma GCC diagnostic pop
        } else {
            std::cerr << "[!] Warning: notify binary not found at ./notify" << std::endl;
        }
    }

public:
    static void send(const std::string& title, const std::string& message, const std::string& urgency = "normal") {
        std::string fullMessage = title + ": " + message;
        sendViaNotifier(fullMessage);
    }
    
    static void macSpoofed(const std::string& iface, const std::string& newMAC) {
        std::string message = "MAC Spoofed - Interface: " + iface + ", New MAC: " + newMAC;
        sendViaNotifier(message);
    }
    
    static void internetRestored(const std::string& iface) {
        std::string message = "Internet Restored - Connection active on " + iface;
        sendViaNotifier(message);
    }
    
    static void internetLost(const std::string& iface) {
        std::string message = "Internet Lost - No connection on " + iface;
        sendViaNotifier(message);
    }
    
    static void wifiConnected(const std::string& ssid) {
        std::string message = "WiFi Connected - Network: " + ssid;
        sendViaNotifier(message);
    }
    
    static void wifiDisconnected() {
        std::string message = "WiFi Disconnected - Network connection lost";
        sendViaNotifier(message);
    }
};

// Network configuration class
class NetworkConfig {
public:
    struct InterfaceInfo {
        std::string name;
        std::string currentMAC;
        std::string type;
        bool isUp;
        bool isConnected;
    };
    
    static std::vector<InterfaceInfo> discoverInterfaces() {
        std::vector<InterfaceInfo> interfaces;
        
        std::string cmd = "ls /sys/class/net/ 2>/dev/null";
        FILE* pipe = popen(cmd.c_str(), "r");
        if (!pipe) return interfaces;
        
        char buffer[256];
        while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
            std::string ifaceName = buffer;
            ifaceName.erase(ifaceName.find_last_not_of("\n\r") + 1);
            
            if (ifaceName == "lo") continue;
            
            InterfaceInfo info;
            info.name = ifaceName;
            info.currentMAC = getCurrentMAC(ifaceName);
            info.type = getInterfaceType(ifaceName);
            info.isUp = isInterfaceUp(ifaceName);
            info.isConnected = isWiFiConnected(ifaceName);
            
            interfaces.push_back(info);
        }
        pclose(pipe);
        
        return interfaces;
    }
    
    static bool isWiFiConnected(const std::string& iface) {
        std::string cmd = "iwgetid " + iface + " -r 2>/dev/null";
        FILE* pipe = popen(cmd.c_str(), "r");
        if (!pipe) return false;
        
        char buffer[256];
        bool connected = (fgets(buffer, sizeof(buffer), pipe) != nullptr);
        pclose(pipe);
        
        return connected;
    }
    
    static bool hasInternetConnection() {
        // Method 1: Check for captive portal using Apple's detection
        FILE* pipe = popen("curl -s --connect-timeout 3 --max-time 5 http://captive.apple.com/hotspot-detect.html 2>/dev/null", "r");
        if (pipe) {
            char buffer[256];
            std::string response;
            while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
                response += buffer;
            }
            pclose(pipe);
            
            if (response.find("Success") != std::string::npos) {
                return true;
            }
            if (response.find("<html") != std::string::npos || 
                response.find("paused") != std::string::npos ||
                response.find("xfinity") != std::string::npos ||
                response.find("captive") != std::string::npos) {
                return false;
            }
        }
        
        // Method 2: Google connectivity check
        int result = system("curl -s -o /dev/null -w \"%{http_code}\" --connect-timeout 3 http://clients3.google.com/generate_204 2>/dev/null | grep -q \"^204$\"");
        if (result == 0) return true;
        
        // Method 3: HTTPS test
        result = system("curl -s --connect-timeout 3 -o /dev/null -w \"%{http_code}\" https://www.google.com 2>/dev/null | grep -qE \"^(200|301|302)$\"");
        if (result == 0) return true;
        
        // Method 4: DNS fallback
        result = system("nslookup google.com >/dev/null 2>&1");
        if (result == 0) {
            result = system("curl -s --connect-timeout 2 -o /dev/null http://www.google.com 2>/dev/null");
            if (result == 0) return true;
        }
        
        return false;
    }
    
    static std::string getSSID(const std::string& iface) {
        std::string cmd = "iwgetid " + iface + " -r 2>/dev/null";
        FILE* pipe = popen(cmd.c_str(), "r");
        if (!pipe) return "Unknown";
        
        char buffer[256];
        std::string ssid = "Not Connected";
        if (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
            ssid = buffer;
            ssid.erase(ssid.find_last_not_of("\n\r") + 1);
        }
        pclose(pipe);
        
        return ssid;
    }
    
private:
    static std::string getCurrentMAC(const std::string& iface) {
        std::string path = "/sys/class/net/" + iface + "/address";
        std::ifstream file(path);
        std::string mac;
        if (file.is_open()) {
            std::getline(file, mac);
            file.close();
        }
        return mac;
    }
    
    static std::string getInterfaceType(const std::string& iface) {
        std::string wirelessPath = "/sys/class/net/" + iface + "/wireless";
        std::ifstream file(wirelessPath);
        if (file.good()) {
            return "wireless";
        }
        return "ethernet";
    }
    
    static bool isInterfaceUp(const std::string& iface) {
        std::string path = "/sys/class/net/" + iface + "/operstate";
        std::ifstream file(path);
        std::string state;
        if (file.is_open()) {
            std::getline(file, state);
            file.close();
            return (state == "up" || state == "unknown");
        }
        return false;
    }
};

class MACChanger {
private:
    std::string interface;
    std::string newMAC;
    
    int executeCommand(const std::string& cmd, bool silent = false) {
        if (!silent) {
            std::cout << "[*] Executing: " << cmd << std::endl;
        }
        std::string fullCmd = silent ? cmd + " >/dev/null 2>&1" : cmd;
        int result = system(fullCmd.c_str());
        return WEXITSTATUS(result);
    }
    
    std::string generateRandomMAC() {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> dis(0, 255);
        
        std::stringstream ss;
        int firstByte = (dis(gen) & 0xFE) | 0x02;
        ss << std::hex << std::setfill('0') << std::setw(2) << firstByte;
        
        for (int i = 1; i < 6; i++) {
            ss << ":" << std::setw(2) << dis(gen);
        }
        
        return ss.str();
    }
    
    bool isValidMAC(const std::string& mac) {
        if (mac.length() != 17) return false;
        
        for (size_t i = 0; i < mac.length(); i++) {
            if (i % 3 == 2) {
                if (mac[i] != ':') return false;
            } else {
                if (!isxdigit(mac[i])) return false;
            }
        }
        return true;
    }
    
public:
    MACChanger(const std::string& iface) : interface(iface) {}
    
    bool checkRoot() {
        if (geteuid() != 0) {
            std::cerr << "[!] Error: This program must be run as root (use sudo)" << std::endl;
            return false;
        }
        return true;
    }
    
    std::string getCurrentMAC() {
        std::string path = "/sys/class/net/" + interface + "/address";
        std::ifstream file(path);
        std::string mac;
        if (file.is_open()) {
            std::getline(file, mac);
            file.close();
        }
        return mac;
    }
    
    void showCurrentMAC() {
        std::string cmd = "ip link show " + interface + " | grep 'link/ether'";
        std::cout << "\n[*] Current MAC address:" << std::endl;
        int result = system(cmd.c_str());
        (void)result;
    }
    
    bool changeMAC(const std::string& mac = "") {
        if (mac.empty()) {
            newMAC = generateRandomMAC();
            std::cout << "[*] Generated random MAC: " << newMAC << std::endl;
        } else {
            if (!isValidMAC(mac)) {
                std::cerr << "[!] Error: Invalid MAC address format" << std::endl;
                return false;
            }
            newMAC = mac;
        }
        
        std::cout << "\n[1] Bringing interface down..." << std::endl;
        if (executeCommand("ip link set " + interface + " down") != 0) {
            std::cerr << "[!] Error: Failed to bring interface down" << std::endl;
            return false;
        }
        
        std::cout << "[2] Changing MAC address to " << newMAC << "..." << std::endl;
        if (executeCommand("ip link set " + interface + " address " + newMAC) != 0) {
            std::cerr << "[!] Error: Failed to change MAC address" << std::endl;
            executeCommand("ip link set " + interface + " up");
            return false;
        }
        
        std::cout << "[3] Bringing interface up..." << std::endl;
        if (executeCommand("ip link set " + interface + " up") != 0) {
            std::cerr << "[!] Warning: Failed to bring interface up" << std::endl;
            return false;
        }
        
        std::cout << "\n[✓] MAC address changed successfully!" << std::endl;
        return true;
    }
};

class AutoSpoofMonitor {
private:
    std::string targetInterface;
    std::string targetSSID;
    int checkInterval;
    bool isRunning;
    std::string originalMAC;
    bool lockToNetwork;
    bool enableNotifications;
    
public:
    AutoSpoofMonitor(const std::string& iface, const std::string& ssid = "", int interval = 5, bool notifications = true) 
        : targetInterface(iface), targetSSID(ssid), checkInterval(interval), isRunning(false), enableNotifications(notifications) {
        
        MACChanger changer(iface);
        originalMAC = changer.getCurrentMAC();
        lockToNetwork = !ssid.empty();
    }
    
    void start() {
        isRunning = true;
        
        std::cout << "\n╔════════════════════════════════════════════════════════╗" << std::endl;
        std::cout << "║        AUTO-SPOOF MONITOR STARTED                      ║" << std::endl;
        std::cout << "╚════════════════════════════════════════════════════════╝" << std::endl;
        std::cout << "\n[*] Monitoring interface: " << targetInterface << std::endl;
        std::cout << "[*] Original MAC: " << originalMAC << std::endl;
        std::cout << "[*] Check interval: " << checkInterval << " seconds" << std::endl;
        
        if (lockToNetwork) {
            std::cout << "[*] 🔒 LOCKED to target network: \"" << targetSSID << "\"" << std::endl;
            std::cout << "[*] Spoofing will ONLY occur on this network" << std::endl;
        } else {
            std::cout << "[*] 🔓 Monitor mode: ANY network" << std::endl;
        }
        
        std::cout << "\n[i] Conditions for auto-spoof:" << std::endl;
        std::cout << "    1. WiFi is connected to " << (lockToNetwork ? "TARGET SSID" : "an SSID") << std::endl;
        std::cout << "    2. No internet connection detected" << std::endl;
        std::cout << "\n[*] Press Ctrl+C to stop monitoring" << std::endl;
        std::cout << "[*] Monitoring silently... (only events will be logged)\n" << std::endl;
        std::cout << "────────────────────────────────────────────────────────" << std::endl;
        
        // Send startup notification
        if (enableNotifications) {
            std::string msg = "Monitoring " + targetInterface;
            if (lockToNetwork) {
                msg += ", Locked to: " + targetSSID;
            }
            Notifier::send("MAC Auto-Spoof Started", msg, "low");
        }
        
        int cycle = 0;
        bool lastSpoofed = false;
        bool lastHadInternet = true;
        bool lastWifiConnected = false;
        std::string lastSeenSSID = "";
        bool lastOnTargetNetwork = true;
        
        while (isRunning) {
            cycle++;
            
            bool wifiConnected = NetworkConfig::isWiFiConnected(targetInterface);
            std::string currentSSID = NetworkConfig::getSSID(targetInterface);
            
            if (wifiConnected != lastWifiConnected) {
                auto now = std::chrono::system_clock::now();
                std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                std::string timeStr = std::ctime(&now_time);
                timeStr.erase(timeStr.find_last_not_of("\n\r") + 1);
                
                std::cout << "\n[" << timeStr << "]" << std::endl;
                if (wifiConnected) {
                    std::cout << "  📶 WiFi CONNECTED (SSID: " << currentSSID << ")" << std::endl;
                    if (enableNotifications) Notifier::wifiConnected(currentSSID);
                } else {
                    std::cout << "  📵 WiFi DISCONNECTED" << std::endl;
                    if (enableNotifications) Notifier::wifiDisconnected();
                }
                std::cout << "────────────────────────────────────────────────────────" << std::endl;
                lastWifiConnected = wifiConnected;
                lastSeenSSID = currentSSID;
            }
            
            if (wifiConnected && !lastSeenSSID.empty() && lastSeenSSID != currentSSID) {
                auto now = std::chrono::system_clock::now();
                std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                std::string timeStr = std::ctime(&now_time);
                timeStr.erase(timeStr.find_last_not_of("\n\r") + 1);
                
                std::cout << "\n[" << timeStr << "]" << std::endl;
                std::cout << "  🔄 Network changed: " << lastSeenSSID << " → " << currentSSID << std::endl;
                std::cout << "────────────────────────────────────────────────────────" << std::endl;
                lastSeenSSID = currentSSID;
            }
            
            bool onTargetNetwork = true;
            if (lockToNetwork) {
                onTargetNetwork = (currentSSID == targetSSID);
                
                if (wifiConnected && onTargetNetwork != lastOnTargetNetwork) {
                    auto now = std::chrono::system_clock::now();
                    std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                    std::string timeStr = std::ctime(&now_time);
                    timeStr.erase(timeStr.find_last_not_of("\n\r") + 1);
                    
                    std::cout << "\n[" << timeStr << "]" << std::endl;
                    if (onTargetNetwork) {
                        std::cout << "  ✓ On target network \"" << targetSSID << "\"" << std::endl;
                    } else {
                        std::cout << "  🔒 Not on target network (Target: \"" << targetSSID << "\")" << std::endl;
                        std::cout << "  → Spoofing PAUSED" << std::endl;
                    }
                    std::cout << "────────────────────────────────────────────────────────" << std::endl;
                    lastOnTargetNetwork = onTargetNetwork;
                }
                
                if (wifiConnected && !onTargetNetwork) {
                    lastSpoofed = false;
                    std::this_thread::sleep_for(std::chrono::seconds(checkInterval));
                    continue;
                }
            }
            
            if (wifiConnected && onTargetNetwork) {
                bool hasInternet = NetworkConfig::hasInternetConnection();
                
                if (hasInternet != lastHadInternet) {
                    auto now = std::chrono::system_clock::now();
                    std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                    std::string timeStr = std::ctime(&now_time);
                    timeStr.erase(timeStr.find_last_not_of("\n\r") + 1);
                    
                    std::cout << "\n[" << timeStr << "]" << std::endl;
                    if (hasInternet) {
                        std::cout << "  ✓ Internet RESTORED" << std::endl;
                        if (enableNotifications) Notifier::internetRestored(targetInterface);
                    } else {
                        std::cout << "  ✗ Internet LOST" << std::endl;
                        if (enableNotifications) Notifier::internetLost(targetInterface);
                    }
                    std::cout << "────────────────────────────────────────────────────────" << std::endl;
                    lastHadInternet = hasInternet;
                }
                
                if (!hasInternet) {
                    if (!lastSpoofed) {
                        auto now = std::chrono::system_clock::now();
                        std::time_t now_time = std::chrono::system_clock::to_time_t(now);
                        std::string timeStr = std::ctime(&now_time);
                        timeStr.erase(timeStr.find_last_not_of("\n\r") + 1);
                        
                        std::cout << "\n[" << timeStr << "]" << std::endl;
                        std::cout << "  ⚠️  WiFi connected but NO INTERNET detected!" << std::endl;
                        std::cout << "  → Initiating MAC address spoof..." << std::endl;
                        
                        MACChanger changer(targetInterface);
                        if (changer.changeMAC()) {
                            std::cout << "  ✓ MAC spoofed successfully" << std::endl;
                            std::string newMAC = changer.getCurrentMAC();
                            std::cout << "  → New MAC: " << newMAC << std::endl;
                            if (enableNotifications) Notifier::macSpoofed(targetInterface, newMAC);
                            lastSpoofed = true;
                            
                            std::cout << "  → Waiting 10 seconds for network to reconnect..." << std::endl;
                            std::cout << "────────────────────────────────────────────────────────" << std::endl;
                            std::this_thread::sleep_for(std::chrono::seconds(10));
                        } else {
                            std::cout << "  ✗ Failed to spoof MAC" << std::endl;
                            std::cout << "────────────────────────────────────────────────────────" << std::endl;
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

class Menu {
public:
    static void clearScreen() {
        std::cout << "\033[2J\033[1;1H";
    }
    
    static void printBanner() {
        std::cout << "╔════════════════════════════════════════════╗" << std::endl;
        std::cout << "║     MAC Address Auto-Spoofer v2.0          ║" << std::endl;
        std::cout << "║   Automatic Network Detection & Spoofing   ║" << std::endl;
        std::cout << "╚════════════════════════════════════════════╝" << std::endl;
        std::cout << std::endl;
    }
    
    static int mainMenu() {
        std::cout << "Main Menu:" << std::endl;
        std::cout << "────────────────────────────────────────────" << std::endl;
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
        std::cout << "────────────────────────────────────────────────────────────────────" << std::endl;
        
        for (size_t i = 0; i < interfaces.size(); i++) {
            const auto& iface = interfaces[i];
            std::cout << "[" << (i + 1) << "] " << std::left << std::setw(12) << iface.name;
            std::cout << " │ Type: " << std::setw(10) << iface.type;
            std::cout << " │ MAC: " << iface.currentMAC;
            std::cout << " │ " << (iface.isUp ? "UP" : "DOWN");
            
            if (iface.type == "wireless") {
                std::string ssid = NetworkConfig::getSSID(iface.name);
                if (ssid != "Not Connected") {
                    std::cout << " │ SSID: " << ssid;
                }
            }
            std::cout << std::endl;
        }
        
        std::cout << "────────────────────────────────────────────────────────────────────" << std::endl;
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
        std::cout << "────────────────────────────────────────────" << std::endl;
        std::cout << "[1] 🔓 Monitor ANY network (spoof on any WiFi)" << std::endl;
        std::cout << "[2] 🔒 LOCK to specific target network" << std::endl;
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
        std::cout << "────────────────────────────────────────────" << std::endl;
        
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
    std::cout << "  -d, --daemon               Run in background (daemon mode)" << std::endl;
    std::cout << "  -l, --log <file>           Log file path (default: /var/log/macspoof.log)" << std::endl;
    std::cout << "  -h, --help                 Show this help message" << std::endl;
    std::cout << "\nExamples:" << std::endl;
    std::cout << "  " << progName << "                           # Interactive mode" << std::endl;
    std::cout << "  " << progName << " -a wlp5s0                 # Auto-spoof any network" << std::endl;
    std::cout << "  " << progName << " -a wlp5s0 -s \"CoffeeShop\" # Auto-spoof specific SSID" << std::endl;
    std::cout << "  " << progName << " -m wlp5s0                 # Manual one-time change" << std::endl;
    std::cout << "  " << progName << " -a wlp5s0 -t 10 -n        # 10s interval, no notifications" << std::endl;
    std::cout << "  " << progName << " -a wlp5s0 -d              # Run in background" << std::endl;
    std::cout << "  " << progName << " -a wlp5s0 -s \"Cafe\" -d   # Background with SSID lock" << std::endl;
    std::cout << "  " << progName << " -a wlp5s0 -d -l /tmp/mac.log  # Custom log file" << std::endl;
    std::cout << "\nViewing daemon logs:" << std::endl;
    std::cout << "  tail -f /var/log/macspoof.log  # Watch default log" << std::endl;
    std::cout << "  cat /var/log/macspoof.log      # View entire log" << std::endl;
}

int main(int argc, char* argv[]) {
    // Parse command line arguments
    std::string mode = "interactive";
    std::string interface = "";
    std::string targetSSID = "";
    std::string logFile = "/var/log/macspoof.log";
    int interval = 5;
    bool notifications = true;
    bool quiet = false;
    bool daemonMode = false;
    
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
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
        } else if (arg == "-l" || arg == "--log") {
            if (i + 1 < argc) {
                logFile = argv[++i];
            } else {
                std::cerr << "Error: --log requires a file path" << std::endl;
                return 1;
            }
        } else if (arg == "-n" || arg == "--no-notifications") {
            notifications = false;
        } else if (arg == "-q" || arg == "--quiet") {
            quiet = true;
        } else if (arg == "-d" || arg == "--daemon") {
            daemonMode = true;
            quiet = true;
        } else {
            std::cerr << "Unknown option: " << arg << std::endl;
            printUsage(argv[0]);
            return 1;
        }
    }
    
    // Check root privileges
    if (geteuid() != 0) {
        std::cerr << "[!] Error: This program must be run as root" << std::endl;
        std::cerr << "    Please run: sudo " << argv[0] << std::endl;
        return 1;
    }
    
    // Fork into background if daemon mode
    if (daemonMode) {
        pid_t pid = fork();
        
        if (pid < 0) {
            std::cerr << "[!] Error: Failed to fork process" << std::endl;
            return 1;
        }
        
        if (pid > 0) {
            std::cout << "[*] Daemon started with PID: " << pid << std::endl;
            std::cout << "[*] Running in background..." << std::endl;
            std::cout << "[*] Logging to: " << logFile << std::endl;
            std::cout << "[*] To stop: sudo kill " << pid << std::endl;
            std::cout << "[*] View logs: tail -f " << logFile << std::endl;
            return 0;
        }
        
        if (setsid() < 0) {
            return 1;
        }
        
        int logFd = open(logFile.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (logFd < 0) {
            logFd = open("/dev/null", O_WRONLY);
        }
        
        close(STDIN_FILENO);
        close(STDOUT_FILENO);
        close(STDERR_FILENO);
        
        dup2(logFd, STDOUT_FILENO);
        dup2(logFd, STDERR_FILENO);
        open("/dev/null", O_RDONLY);
        
        if (logFd > 2) {
            close(logFd);
        }
        
        auto now = std::chrono::system_clock::now();
        std::time_t now_time = std::chrono::system_clock::to_time_t(now);
        std::string timeStr = std::ctime(&now_time);
        timeStr.erase(timeStr.find_last_not_of("\n\r") + 1);
        std::cout << "\n========================================" << std::endl;
        std::cout << "[" << timeStr << "] Daemon Started" << std::endl;
        std::cout << "Interface: " << interface << std::endl;
        if (!targetSSID.empty()) {
            std::cout << "Locked to SSID: " << targetSSID << std::endl;
        }
        std::cout << "PID: " << getpid() << std::endl;
        std::cout << "========================================" << std::endl;
    }
    
    if (mode == "manual") {
        if (!quiet) {
            Menu::clearScreen();
            Menu::printBanner();
            std::cout << "[*] Manual MAC Change Mode" << std::endl;
            std::cout << "[*] Interface: " << interface << std::endl;
        }
        
        MACChanger changer(interface);
        if (changer.changeMAC()) {
            if (!quiet) {
                changer.showCurrentMAC();
                std::cout << "\n[✓] MAC changed successfully" << std::endl;
            }
            return 0;
        } else {
            std::cerr << "[!] Failed to change MAC" << std::endl;
            return 1;
        }
    } else if (mode == "auto") {
        if (!quiet) {
            Menu::clearScreen();
            Menu::printBanner();
            std::cout << "[*] Auto-Spoof Mode" << std::endl;
            std::cout << "[*] Interface: " << interface << std::endl;
            if (!targetSSID.empty()) {
                std::cout << "[*] 🔒 Locked to SSID: \"" << targetSSID << "\"" << std::endl;
            }
            std::cout << "[*] Interval: " << interval << " seconds" << std::endl;
            std::cout << "[*] Notifications: " << (notifications ? "Enabled" : "Disabled") << std::endl;
        }
        
        AutoSpoofMonitor monitor(interface, targetSSID, interval, notifications);
        monitor.start();
        return 0;
    }
    
    // Interactive mode
    Menu::clearScreen();
    Menu::printBanner();
    
    if (geteuid() != 0) {
        std::cerr << "[!] Error: This program must be run as root" << std::endl;
        std::cerr << "    Please run: sudo ./macchanger" << std::endl;
        return 1;
    }
    
    auto interfaces = NetworkConfig::discoverInterfaces();
    
    if (interfaces.empty()) {
        std::cerr << "[!] No network interfaces found" << std::endl;
        return 1;
    }
    
    while (true) {
        int mode = Menu::mainMenu();
        
        if (mode == 0) {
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
        
        if (mode == 1) {
            std::cout << "\n[*] Manual MAC Change Mode" << std::endl;
            std::cout << "[*] Interface: " << selectedIface.name << std::endl;
            
            MACChanger changer(selectedIface.name);
            if (changer.changeMAC()) {
                changer.showCurrentMAC();
                std::cout << "\n[i] MAC changed successfully" << std::endl;
            }
            
            if (!Menu::confirm("\nReturn to main menu?")) {
                return 0;
            }
            
        } else if (mode == 2) {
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
            
            std::string targetSSID = "";
            if (lockMode == 2) {
                std::string currentSSID = NetworkConfig::getSSID(selectedIface.name);
                targetSSID = Menu::getTargetSSID(currentSSID);
                
                if (targetSSID.empty()) {
                    std::cout << "\n[!] No target SSID provided, cancelling..." << std::endl;
                    continue;
                }
                
                std::cout << "\n[*] Target network locked: \"" << targetSSID << "\"" << std::endl;
            }
            
            std::cout << "\n[*] Starting Auto-Spoof Monitor for " << selectedIface.name << std::endl;
            std::cout << "[*] This will monitor WiFi connection and internet status" << std::endl;
            std::cout << "[*] MAC will be spoofed automatically when:" << std::endl;
            
            if (lockMode == 1) {
                std::cout << "    - WiFi is connected to ANY network AND" << std::endl;
            } else {
                std::cout << "    - WiFi is connected to \"" << targetSSID << "\" AND" << std::endl;
            }
            std::cout << "    - No internet connection is detected" << std::endl;
            
            if (lockMode == 2) {
                std::cout << "\n[i] If you connect to a different network, spoofing will PAUSE" << std::endl;
            }
            
            if (!Menu::confirm("\nStart monitoring?")) {
                continue;
            }
            
            AutoSpoofMonitor monitor(selectedIface.name, targetSSID, 5, true);
            monitor.start();
        }
        
        Menu::clearScreen();
        Menu::printBanner();
    }
    
    return 0;
}

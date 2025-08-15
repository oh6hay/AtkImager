// AtkImager.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#include <iostream>
#include <ws2tcpip.h>
#include <fstream>
#include <string>
#include <windows.h>
#include <vector>
#include <winsock2.h>

void ListPhysicalDisks() {
    std::cout << "Available Physical Disks:\n";
    for (int i = 0; i < 10; ++i) { // Assuming a maximum of 10 physical disks
        std::string diskPath = "\\\\.\\PhysicalDrive" + std::to_string(i);
        HANDLE hDisk = CreateFileA(diskPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hDisk != INVALID_HANDLE_VALUE) {
            std::cout << diskPath << std::endl;
            CloseHandle(hDisk);
        }
    }
}

void ReadDiskAndSend(const std::string& diskPath, const std::string& ipAddress, int port) {
    const int BUFFER_SIZE = 1024 * 1024; // 1 MB

    // Allocate buffer on the heap
    char* buffer = new char[BUFFER_SIZE];

    // Open the disk for raw reading
    std::cerr << "Opening " << diskPath << std::endl;
    HANDLE hDisk = CreateFileA(diskPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDisk == INVALID_HANDLE_VALUE) {
        std::cerr << "Failed to open disk: " << diskPath << " Error: " << GetLastError() << std::endl;
        return;
    }

    // Initialize Winsock
    std::cerr << "Initializing Winsock" << std::endl;
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup failed." << std::endl;
        CloseHandle(hDisk);
        return;
    }

    // Create a socket
    std::cerr << "Creating a socket" << std::endl;
    SOCKET sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == INVALID_SOCKET) {
        std::cerr << "Socket creation failed." << std::endl;
        WSACleanup();
        CloseHandle(hDisk);
        return;
    }

    // Configure the server address
    sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);
    inet_pton(AF_INET, ipAddress.c_str(), &serverAddr.sin_addr);

    // Connect to the server
    std::cerr << "Connecting to server" << std::endl;
    if (connect(sock, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
        std::cerr << "Connection failed to " << ipAddress << ":" << port << std::endl;
        closesocket(sock);
        WSACleanup();
        CloseHandle(hDisk);
        return;
    }

    // Read and send disk data
    std::cerr << "Starting disk read loop" << std::endl;
    int count = 0;
    long total = 0;
    DWORD bytesRead;
    while (ReadFile(hDisk, buffer, BUFFER_SIZE, &bytesRead, NULL) && bytesRead > 0) {
        int sentBytes = send(sock, buffer, bytesRead, 0);
        total += sentBytes;
        if (count++ % 100 == 0) {
            std::cerr << "Done reading " << total << " bytes" << std::endl;
        }
        if (sentBytes == SOCKET_ERROR) {
            std::cerr << "Failed to send data." << std::endl;
            break;
        }
    }

    // Cleanup
    closesocket(sock);
    WSACleanup();
    CloseHandle(hDisk);
    std::cout << "Disk data transfer completed." << std::endl;
}

#include <windows.h>
#include <iostream>

bool EnableDebugPrivilege() {
    HANDLE hToken;
    TOKEN_PRIVILEGES tp;
    LUID luid;

    // Open the process token
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        std::cerr << "[ERROR] Failed to open process token. Error: " << GetLastError() << "\n";
        return false;
    }

    // Lookup the LUID for the debug privilege
    if (!LookupPrivilegeValue(NULL, SE_DEBUG_NAME, &luid)) {
        std::cerr << "[ERROR] Failed to lookup privilege value. Error: " << GetLastError() << "\n";
        CloseHandle(hToken);
        return false;
    }

    // Set up the TOKEN_PRIVILEGES structure
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    // Adjust the token privileges
    if (!AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(TOKEN_PRIVILEGES), NULL, NULL)) {
        std::cerr << "[ERROR] Failed to adjust token privileges. Error: " << GetLastError() << "\n";
        CloseHandle(hToken);
        return false;
    }

    // Check for errors
    if (GetLastError() == ERROR_NOT_ALL_ASSIGNED) {
        std::cerr << "[ERROR] The process does not have the necessary privilege.\n";
        CloseHandle(hToken);
        return false;
    }

    std::cout << "[INFO] Debug privilege enabled successfully.\n";
    CloseHandle(hToken);
    return true;
}


void ReadRAMAndSend(const std::string& ipAddress, int port) {
    const int BUFFER_SIZE = 1024 * 1024; // 1 MB buffer
    char* buffer = new char[BUFFER_SIZE];
    DWORDLONG totalBytesRead = 0; // Tracks the total bytes read
    DWORDLONG totalBytesSent = 0; // Tracks the total bytes sent

    std::cout << "[INFO] Starting RAM capture process...\n";

    if (!EnableDebugPrivilege()) {
        std::cerr << "[ERROR] Failed to enable debug privileges. Exiting...\n";
        return;
    }

    // Phase 1: Open PhysicalMemory
    std::cout << "[PHASE 1] Opening \\.\PhysicalMemory for raw access...\n";
    HANDLE hMemory = CreateFileA("\\\\.\\PhysicalMemory", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hMemory == INVALID_HANDLE_VALUE) {
        std::cerr << "[ERROR] Failed to open physical memory. Error: " << GetLastError() << "\n";
        delete[] buffer;
        return;
    }
    std::cout << "[INFO] Successfully opened \\.\PhysicalMemory.\n";

    // Phase 2: Initialize Winsock
    std::cout << "[PHASE 2] Initializing Winsock...\n";
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "[ERROR] WSAStartup failed.\n";
        CloseHandle(hMemory);
        delete[] buffer;
        return;
    }
    std::cout << "[INFO] Winsock initialized successfully.\n";

    // Phase 3: Establish Connection
    std::cout << "[PHASE 3] Establishing connection to " << ipAddress << ":" << port << "...\n";
    SOCKET sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == INVALID_SOCKET) {
        std::cerr << "[ERROR] Socket creation failed.\n";
        WSACleanup();
        CloseHandle(hMemory);
        delete[] buffer;
        return;
    }

    sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);
    inet_pton(AF_INET, ipAddress.c_str(), &serverAddr.sin_addr);

    if (connect(sock, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
        std::cerr << "[ERROR] Connection to " << ipAddress << ":" << port << " failed.\n";
        closesocket(sock);
        WSACleanup();
        CloseHandle(hMemory);
        delete[] buffer;
        return;
    }
    std::cout << "[INFO] Connection established successfully.\n";

    // Phase 4: Read and Send RAM Data
    std::cout << "[PHASE 4] Reading RAM and sending data...\n";

    DWORD bytesRead;
    LARGE_INTEGER offset = { 0 }; // Start at address 0
    int progressCounter = 0; // Tracks progress for every 100 MB

    while (true) {
        SetFilePointerEx(hMemory, offset, NULL, FILE_BEGIN);

        if (!ReadFile(hMemory, buffer, BUFFER_SIZE, &bytesRead, NULL) || bytesRead == 0) {
            std::cerr << "[INFO] End of readable memory or read error occurred.\n";
            break;
        }

        totalBytesRead += bytesRead;
        int sentBytes = send(sock, buffer, bytesRead, 0);

        if (sentBytes == SOCKET_ERROR) {
            std::cerr << "[ERROR] Failed to send data over the network.\n";
            break;
        }

        totalBytesSent += sentBytes;
        offset.QuadPart += bytesRead;

        // Print progress for every 100 MB read
        if (totalBytesRead / (100 * 1024 * 1024) > progressCounter) {
            progressCounter++;
            std::cout << "[PROGRESS] " << totalBytesRead / (1024 * 1024) << " MB read, "
                << totalBytesSent / (1024 * 1024) << " MB sent.\n";
        }
    }

    // Cleanup
    std::cout << "[PHASE 5] Cleaning up resources...\n";
    closesocket(sock);
    WSACleanup();
    CloseHandle(hMemory);
    delete[] buffer;

    std::cout << "[INFO] RAM capture process completed successfully.\n";
    std::cout << "[SUMMARY] Total bytes read: " << totalBytesRead / (1024 * 1024) << " MB.\n";
    std::cout << "[SUMMARY] Total bytes sent: " << totalBytesSent / (1024 * 1024) << " MB.\n";
}


#include <iostream>
#include <string>
#include <vector>

// Assuming ReadDiskAndSend and ReadRAMAndSend functions are already implemented

int main(int argc, char* argv[]) {
    // Welcome Message
    std::cout << "=============================\n";
    std::cout << " Forensic Disk and RAM Imager\n";
    std::cout << "=============================\n\n";

    if (argc == 1) {
        // No arguments: List available disks
        std::cout << "[INFO] No arguments provided. Listing available physical disks...\n";
        ListPhysicalDisks();  // Function to list physical disks
        std::cout << "\n[INFO] To capture data, use the following format:\n";
        std::cout << "       <operation> <target> <IPAddress> <Port>\n";
        std::cout << "       - operation: 'disk' or 'ram'\n";
        std::cout << "       - target: Disk path for 'disk', ignored for 'ram'\n";
        std::cout << "       - IPAddress: Receiver's IP address\n";
        std::cout << "       - Port: Receiver's TCP port\n";
    }
    else if (argc == 5) {
        std::string operation = argv[1];
        std::string target = argv[2];
        std::string ipAddress = argv[3];
        int port = std::stoi(argv[4]);

        // Operation Feedback
        std::cout << "[INFO] Starting operation: " << operation << "\n";
        std::cout << "[INFO] Target: " << (operation == "disk" ? target : "N/A") << "\n";
        std::cout << "[INFO] Sending data to " << ipAddress << ":" << port << "\n";

        if (operation == "disk") {
            // Disk Capture
            std::cout << "[INFO] Preparing to read from disk: " << target << "\n";
            ReadDiskAndSend(target, ipAddress, port);
        }
        else if (operation == "ram") {
            // RAM Capture
            std::cout << "[INFO] Preparing to read system RAM...\n";
            ReadRAMAndSend(ipAddress, port);
        }
        else {
            std::cerr << "[ERROR] Invalid operation: " << operation << "\n";
            std::cerr << "        Use 'disk' or 'ram' as the operation.\n";
        }
    }
    else {
        // Incorrect arguments
        std::cerr << "[ERROR] Incorrect arguments provided.\n";
        std::cerr << "        Usage:\n";
        std::cerr << "          No arguments: Lists available disks.\n";
        std::cerr << "          With arguments: <operation> <target> <IPAddress> <Port>\n";
        std::cerr << "          - operation: 'disk' or 'ram'\n";
        std::cerr << "          - target: Disk path for 'disk', ignored for 'ram'\n";
    }

    std::cout << "\n[INFO] Operation complete. Exiting program.\n";
    return 0;
}

// Run program: Ctrl + F5 or Debug > Start Without Debugging menu
// Debug program: F5 or Debug > Start Debugging menu

// Tips for Getting Started: 
//   1. Use the Solution Explorer window to add/manage files
//   2. Use the Team Explorer window to connect to source control
//   3. Use the Output window to see build output and other messages
//   4. Use the Error List window to view errors
//   5. Go to Project > Add New Item to create new code files, or Project > Add Existing Item to add existing code files to the project
//   6. In the future, to open this project again, go to File > Open > Project and select the .sln file

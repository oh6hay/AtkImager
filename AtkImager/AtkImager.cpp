// AtkImager.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#include <iostream>
#include <ws2tcpip.h>
#include <fstream>
#include <string>
#include <windows.h>
#include <vector>
#include <winsock2.h>
#include <iomanip>
#include <zlib.h>

#pragma comment(lib, "ws2_32.lib")
// vcpkg handles zlib linking automatically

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

void ReadDiskAndSend(const std::string& diskPath, const std::string& ipAddress, int port, bool useCompression) {
    const int BUFFER_SIZE = 1024 * 1024; // 1 MB
    const int COMPRESSED_BUFFER_SIZE = BUFFER_SIZE + (BUFFER_SIZE / 1000) + 12; // zlib overhead

    // Allocate buffers on the heap
    char* buffer = new char[BUFFER_SIZE];
    char* compressedBuffer = new char[COMPRESSED_BUFFER_SIZE];

    // Open the disk for raw reading
    std::cerr << "Opening " << diskPath << std::endl;
    HANDLE hDisk = CreateFileA(diskPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDisk == INVALID_HANDLE_VALUE) {
        std::cerr << "Failed to open disk: " << diskPath << " Error: " << GetLastError() << std::endl;
        delete[] buffer;
        delete[] compressedBuffer;
        return;
    }

    // Initialize Winsock
    std::cerr << "Initializing Winsock" << std::endl;
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup failed." << std::endl;
        CloseHandle(hDisk);
        delete[] buffer;
        delete[] compressedBuffer;
        return;
    }

    // Create a socket
    std::cerr << "Creating a socket" << std::endl;
    SOCKET sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == INVALID_SOCKET) {
        std::cerr << "Socket creation failed." << std::endl;
        WSACleanup();
        CloseHandle(hDisk);
        delete[] buffer;
        delete[] compressedBuffer;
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
        delete[] buffer;
        delete[] compressedBuffer;
        return;
    }

    // Initialize compression if enabled
    z_stream zs = {};
    if (useCompression) {
        std::cerr << "Initializing gzip compression" << std::endl;
        if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
            std::cerr << "Failed to initialize compression" << std::endl;
            closesocket(sock);
            WSACleanup();
            CloseHandle(hDisk);
            delete[] buffer;
            delete[] compressedBuffer;
            return;
        }
    }

    // Read and send disk data
    std::cerr << "Starting disk read loop (compression: " << (useCompression ? "enabled" : "disabled") << ")" << std::endl;
    int count = 0;
    long long totalRead = 0;
    long long totalSent = 0;
    DWORD bytesRead;

    while (ReadFile(hDisk, buffer, BUFFER_SIZE, &bytesRead, NULL) && bytesRead > 0) {
        totalRead += bytesRead;
        int sentBytes = 0;

        if (useCompression) {
            // Compress the data
            zs.next_in = (Bytef*)buffer;
            zs.avail_in = bytesRead;
            zs.next_out = (Bytef*)compressedBuffer;
            zs.avail_out = COMPRESSED_BUFFER_SIZE;

            int result = deflate(&zs, Z_NO_FLUSH);
            if (result != Z_OK) {
                std::cerr << "Compression error: " << result << std::endl;
                break;
            }

            int compressedSize = COMPRESSED_BUFFER_SIZE - zs.avail_out;
            if (compressedSize > 0) {
                sentBytes = send(sock, compressedBuffer, compressedSize, 0);
                totalSent += sentBytes;

                // Reset output buffer for next iteration
                zs.next_out = (Bytef*)compressedBuffer;
                zs.avail_out = COMPRESSED_BUFFER_SIZE;
            }
        }
        else {
            // Send uncompressed data
            sentBytes = send(sock, buffer, bytesRead, 0);
            totalSent += sentBytes;
        }

        if (count++ % 100 == 0) {
            std::cerr << "Read: " << totalRead / (1024 * 1024) << " MB, Sent: " << totalSent / (1024 * 1024) << " MB";
            if (useCompression && totalRead > 0) {
                double ratio = (double)totalSent / totalRead * 100.0;
                std::cerr << " (Compression: " << std::fixed << std::setprecision(1) << ratio << "%)";
            }
            std::cerr << std::endl;
        }

        if (sentBytes == SOCKET_ERROR) {
            std::cerr << "Failed to send data." << std::endl;
            break;
        }
    }

    // Finalize compression if enabled
    if (useCompression) {
        std::cerr << "Finalizing compression stream" << std::endl;
        zs.next_in = nullptr;
        zs.avail_in = 0;

        int result;
        do {
            zs.next_out = (Bytef*)compressedBuffer;
            zs.avail_out = COMPRESSED_BUFFER_SIZE;

            result = deflate(&zs, Z_FINISH);

            int compressedSize = COMPRESSED_BUFFER_SIZE - zs.avail_out;
            if (compressedSize > 0) {
                int sentBytes = send(sock, compressedBuffer, compressedSize, 0);
                totalSent += sentBytes;
            }
        } while (result == Z_OK);

        deflateEnd(&zs);
    }

    // Cleanup
    closesocket(sock);
    WSACleanup();
    CloseHandle(hDisk);
    delete[] buffer;
    delete[] compressedBuffer;

    std::cout << "Disk data transfer completed." << std::endl;
    std::cout << "Total read: " << totalRead / (1024 * 1024) << " MB" << std::endl;
    std::cout << "Total sent: " << totalSent / (1024 * 1024) << " MB" << std::endl;
    if (useCompression && totalRead > 0) {
        double ratio = (double)totalSent / totalRead * 100.0;
        std::cout << "Compression ratio: " << std::fixed << std::setprecision(1) << ratio << "%" << std::endl;
    }
}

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

void ReadRAMAndSend(const std::string& ipAddress, int port, bool useCompression) {
    const int BUFFER_SIZE = 1024 * 1024; // 1 MB buffer
    const int COMPRESSED_BUFFER_SIZE = BUFFER_SIZE + (BUFFER_SIZE / 1000) + 12; // zlib overhead

    char* buffer = new char[BUFFER_SIZE];
    char* compressedBuffer = new char[COMPRESSED_BUFFER_SIZE];
    DWORDLONG totalBytesRead = 0; // Tracks the total bytes read
    DWORDLONG totalBytesSent = 0; // Tracks the total bytes sent

    std::cout << "[INFO] Starting RAM capture process (compression: " << (useCompression ? "enabled" : "disabled") << ")...\n";

    if (!EnableDebugPrivilege()) {
        std::cerr << "[ERROR] Failed to enable debug privileges. Exiting...\n";
        delete[] buffer;
        delete[] compressedBuffer;
        return;
    }

    // Phase 1: Open PhysicalMemory
    std::cout << "[PHASE 1] Opening \\.\PhysicalMemory for raw access...\n";
    HANDLE hMemory = CreateFileA("\\\\.\\PhysicalMemory", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hMemory == INVALID_HANDLE_VALUE) {
        std::cerr << "[ERROR] Failed to open physical memory. Error: " << GetLastError() << "\n";
        delete[] buffer;
        delete[] compressedBuffer;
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
        delete[] compressedBuffer;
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
        delete[] compressedBuffer;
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
        delete[] compressedBuffer;
        return;
    }
    std::cout << "[INFO] Connection established successfully.\n";

    // Initialize compression if enabled
    z_stream zs = {};
    if (useCompression) {
        std::cout << "[INFO] Initializing gzip compression for RAM capture...\n";
        if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
            std::cerr << "[ERROR] Failed to initialize compression\n";
            closesocket(sock);
            WSACleanup();
            CloseHandle(hMemory);
            delete[] buffer;
            delete[] compressedBuffer;
            return;
        }
    }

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
        int sentBytes = 0;

        if (useCompression) {
            // Compress the data
            zs.next_in = (Bytef*)buffer;
            zs.avail_in = bytesRead;
            zs.next_out = (Bytef*)compressedBuffer;
            zs.avail_out = COMPRESSED_BUFFER_SIZE;

            int result = deflate(&zs, Z_NO_FLUSH);
            if (result != Z_OK) {
                std::cerr << "[ERROR] Compression error: " << result << std::endl;
                break;
            }

            int compressedSize = COMPRESSED_BUFFER_SIZE - zs.avail_out;
            if (compressedSize > 0) {
                sentBytes = send(sock, compressedBuffer, compressedSize, 0);
                totalBytesSent += sentBytes;

                // Reset output buffer for next iteration
                zs.next_out = (Bytef*)compressedBuffer;
                zs.avail_out = COMPRESSED_BUFFER_SIZE;
            }
        }
        else {
            // Send uncompressed data
            sentBytes = send(sock, buffer, bytesRead, 0);
            totalBytesSent += sentBytes;
        }

        if (sentBytes == SOCKET_ERROR) {
            std::cerr << "[ERROR] Failed to send data over the network.\n";
            break;
        }

        offset.QuadPart += bytesRead;

        // Print progress for every 100 MB read
        if (totalBytesRead / (100 * 1024 * 1024) > progressCounter) {
            progressCounter++;
            std::cout << "[PROGRESS] " << totalBytesRead / (1024 * 1024) << " MB read, "
                << totalBytesSent / (1024 * 1024) << " MB sent";
            if (useCompression && totalBytesRead > 0) {
                double ratio = (double)totalBytesSent / totalBytesRead * 100.0;
                std::cout << " (Compression: " << std::fixed << std::setprecision(1) << ratio << "%)";
            }
            std::cout << ".\n";
        }
    }

    // Finalize compression if enabled
    if (useCompression) {
        std::cout << "[INFO] Finalizing compression stream...\n";
        zs.next_in = nullptr;
        zs.avail_in = 0;

        int result;
        do {
            zs.next_out = (Bytef*)compressedBuffer;
            zs.avail_out = COMPRESSED_BUFFER_SIZE;

            result = deflate(&zs, Z_FINISH);

            int compressedSize = COMPRESSED_BUFFER_SIZE - zs.avail_out;
            if (compressedSize > 0) {
                int sentBytes = send(sock, compressedBuffer, compressedSize, 0);
                totalBytesSent += sentBytes;
            }
        } while (result == Z_OK);

        deflateEnd(&zs);
    }

    // Cleanup
    std::cout << "[PHASE 5] Cleaning up resources...\n";
    closesocket(sock);
    WSACleanup();
    CloseHandle(hMemory);
    delete[] buffer;
    delete[] compressedBuffer;

    std::cout << "[INFO] RAM capture process completed successfully.\n";
    std::cout << "[SUMMARY] Total bytes read: " << totalBytesRead / (1024 * 1024) << " MB.\n";
    std::cout << "[SUMMARY] Total bytes sent: " << totalBytesSent / (1024 * 1024) << " MB.\n";
    if (useCompression && totalBytesRead > 0) {
        double ratio = (double)totalBytesSent / totalBytesRead * 100.0;
        std::cout << "[SUMMARY] Compression ratio: " << std::fixed << std::setprecision(1) << ratio << "%.\n";
    }
}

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
        std::cout << "       <operation> <target> <IPAddress> <Port> <compression>\n";
        std::cout << "       - operation: 'disk' or 'ram'\n";
        std::cout << "       - target: Disk path for 'disk', ignored for 'ram'\n";
        std::cout << "       - IPAddress: Receiver's IP address\n";
        std::cout << "       - Port: Receiver's TCP port\n";
        std::cout << "       - compression: 'comp' or 'nocomp'\n";
    }
    else if (argc == 6) {
        std::string operation = argv[1];
        std::string target = argv[2];
        std::string ipAddress = argv[3];
        int port = std::stoi(argv[4]);
        std::string compression = argv[5];

        bool useCompression = (compression == "comp");

        // Operation Feedback
        std::cout << "[INFO] Starting operation: " << operation << "\n";
        std::cout << "[INFO] Target: " << (operation == "disk" ? target : "N/A") << "\n";
        std::cout << "[INFO] Sending data to " << ipAddress << ":" << port << "\n";
        std::cout << "[INFO] Compression: " << (useCompression ? "enabled" : "disabled") << "\n";

        if (operation == "disk") {
            // Disk Capture
            std::cout << "[INFO] Preparing to read from disk: " << target << "\n";
            ReadDiskAndSend(target, ipAddress, port, useCompression);
        }
        else if (operation == "ram") {
            // RAM Capture
            std::cout << "[INFO] Preparing to read system RAM...\n";
            ReadRAMAndSend(ipAddress, port, useCompression);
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
        std::cerr << "          With arguments: <operation> <target> <IPAddress> <Port> <compression>\n";
        std::cerr << "          - operation: 'disk' or 'ram'\n";
        std::cerr << "          - target: Disk path for 'disk', ignored for 'ram'\n";
        std::cerr << "          - compression: 'comp' or 'nocomp'\n";
    }

    std::cout << "\n[INFO] Operation complete. Exiting program.\n";
    return 0;
}

// Run program: Ctrl + F5 or Debug > Start Without Debugging menu
// Debug program: F5 or Debug > Start Debugging menu
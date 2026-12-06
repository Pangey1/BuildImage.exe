#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <cctype>
#include <algorithm>
#include <filesystem>
#include <cstdlib>
#include <cstdio>
#include <chrono>
#include <thread>
#include <windows.h>

namespace fs = std::filesystem;

typedef std::vector<int> IntRow;
typedef std::vector<IntRow> IntMatrix;

struct RGB {
    uint8_t r, g, b;
};

enum DetectedFileType {
    TYPE_UNKNOWN = 0,
    TYPE_IMAGE = 1,
    TYPE_GIF_ANIM = 2,
    TYPE_VIDEO = 3
};
std::wstring Utf8ToWString(const std::string& str) {
    if (str.empty()) return L"";
    int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), int(str.size()), NULL, 0);
    std::wstring result(sizeNeeded, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), int(str.size()), &result.at(0), sizeNeeded);
    return result;
}

std::string WStringToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), int(wstr.size()), NULL, 0, NULL, NULL);
    std::string result(sizeNeeded, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), int(wstr.size()), &result.at(0), sizeNeeded, NULL, NULL);
    return result;
}

fs::path PathFromUtf8(const std::string& utf8Path) {
    return fs::path(Utf8ToWString(utf8Path));
}

std::wstring GetExeDirectory() {
    std::vector<wchar_t> buffer(MAX_PATH, 0);
    GetModuleFileNameW(NULL, buffer.data(), MAX_PATH);
    std::wstring path(buffer.data());
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos) return path.substr(0, pos);
    return L".";
}

void PauseIfInteractive(bool isDragAndDrop) {
    if (isDragAndDrop) {
        std::cout << "\n";
        system("pause");
    }
}
RGB GetColorFromPalette(int value) {
    RGB color = { 0, 0, 0 };
    if (value < 0) value = 0;
    if (value > 200) value = 200;

    if (value >= 0 && value <= 40) {
        uint8_t gray = (uint8_t)((value * 255) / 40);
        color = { gray, gray, gray };
    }
    else if (value >= 41 && value <= 80) {
        int t = value - 41;
        color.r = 255; color.g = (uint8_t)((t * 255) / 39); color.b = 0;
    }
    else if (value >= 81 && value <= 120) {
        int t = value - 81;
        color.r = (uint8_t)(255 - ((t * 255) / 39)); color.g = 255; color.b = 0;
    }
    else if (value >= 121 && value <= 160) {
        int t = value - 121;
        color.r = 0; color.g = (uint8_t)((t * 255) / 39); color.b = 255;
    }
    else if (value >= 161 && value <= 200) {
        int t = value - 161;
        color.r = (uint8_t)((t * 255) / 39); color.g = 0; color.b = (uint8_t)(255 - ((t * 100) / 39));
    }
    return color;
}

std::string Trim(const std::string& s) {
    size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, (last - first + 1));
}

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)(std::tolower(c)); });
    return s;
}

int ParseToken(std::string token, bool forceHex) {
    token = Trim(token);
    if (token.empty()) return -1;

    if (token.length() >= 3 && token.at(0) == '0' && (token.at(1) == 'x' || token.at(1) == 'X')) {
        try {
            unsigned int hexVal = 0;
            std::stringstream ss;
            ss << std::hex << token.substr(2);
            ss >> hexVal;
            if (ss.fail()) return -1;
            return int(hexVal);
        }
        catch (...) { return -1; }
    }

    bool hasHexLetter = false;
    for (char ch : token) {
        char up = (char)(std::toupper((unsigned char)(ch)));
        if (up >= 'A' && up <= 'F') {
            hasHexLetter = true;
            break;
        }
    }

    if (forceHex || hasHexLetter) {
        try {
            unsigned int hexVal = 0;
            std::stringstream ss;
            ss << std::hex << token;
            ss >> hexVal;
            if (ss.fail()) return -1;
            return int(hexVal);
        }
        catch (...) { return -1; }
    }

    try {
        return std::stoi(token);
    }
    catch (...) { return -1; }
}
fs::path ResolveFFmpegPath(const std::wstring& providedArg, bool interactive) {
    if (!providedArg.empty()) {
        fs::path p(providedArg);
        if (fs::exists(p)) return fs::absolute(p);
    }

    fs::path localExe = fs::path(GetExeDirectory()) / L"ffmpeg.exe";
    if (fs::exists(localExe)) return localExe;

    if (fs::exists(L"ffmpeg.exe")) return fs::absolute(L"ffmpeg.exe");

    if (interactive) {
        std::cout << "\x1B[33m[FFmpeg Required] ffmpeg.exe was not found next to BuildImage.exe.\x1B[0m\n";
        std::cout << "Drag and drop ffmpeg.exe here and press Enter: ";
        std::wstring userPath;
        std::getline(std::wcin, userPath);
        if (!userPath.empty() && userPath.front() == L'\x22') userPath.erase(0, 1);
        if (!userPath.empty() && userPath.back() == L'\x22') userPath.pop_back();
        if (!userPath.empty() && fs::exists(userPath)) {
            return fs::absolute(userPath);
        }
    }
    return fs::path();
}

DetectedFileType DetectTxtContentType(const fs::path& filePath) {
    std::ifstream file(filePath);
    if (!file.is_open()) return TYPE_UNKNOWN;

    std::string line;
    bool firstMeaningfulLineChecked = false;
    while (std::getline(file, line)) {
        size_t commentPos = line.find("//");
        if (commentPos != std::string::npos) line = line.substr(0, commentPos);
        line = Trim(line);
        if (line.empty()) continue;

        if (!firstMeaningfulLineChecked) {
            firstMeaningfulLineChecked = true;
            if (ToLower(line).rfind("sound", 0) == 0) {
                return TYPE_VIDEO;
            }
        }

        if (line.size() >= 2 && line.substr(line.size() - 2) == "};") {
            return TYPE_GIF_ANIM;
        }
    }

    return firstMeaningfulLineChecked ? TYPE_IMAGE : TYPE_UNKNOWN;
}

void ShowHelp() {
    std::cout << "=========================================================================\n";
    std::cout << " Compiler 'Creation of Pictures, GIFs & Videos' (Engine Mode v4.6)\n";
    std::cout << "=========================================================================\n\n";
    std::cout << "1. DRAG-AND-DROP MODE (Easiest):\n";
    std::cout << "   Simply drag and drop any .txt file onto BuildImage.exe!\n";
    std::cout << "   It will auto-detect Image, GIF, or Video and build it automatically.\n\n";
    std::cout << "2. COMMAND LINE MODES:\n";
    std::cout << "   Static Image : BuildImage.exe -o image.txt -b picture.bmp [-hex]\n";
    std::cout << "   GIF Anim     : BuildImage.exe -g anim.txt -o anim.gif [-fps 60] [-hex]\n";
    std::cout << "   Video        : BuildImage.exe -o movie.txt -b video.mp4 [-fps 60] [-hex]\n";
    std::cout << "   Optional     : -f <path_to_ffmpeg.exe> (auto-detected if placed nearby)\n\n";
    std::cout << "3. SUPPORTED VALUE FORMATS (Automatic):\n";
    std::cout << "   - Decimal  : 000..200\n";
    std::cout << "   - Pure HEX : 00..FF\n";
    std::cout << "   - C++ HEX  : 0x00..0xFF\n";
    std::cout << "=========================================================================\n";
}

std::vector<std::wstring> SplitByComma(const std::wstring& s) {
    std::vector<std::wstring> result;
    std::wstringstream ss(s);
    std::wstring item;
    while (std::getline(ss, item, L',')) {
        size_t first = item.find_first_not_of(L" \t\r\n");
        if (first != std::wstring::npos) {
            size_t last = item.find_last_not_of(L" \t\r\n");
            result.push_back(item.substr(first, last - first + 1));
        }
    }
    return result;
}
bool WriteBMP(const fs::path& outputFile, const IntMatrix& imageMatrix) {
    if (imageMatrix.empty() || imageMatrix.front().empty()) {
        std::cerr << "\x1B[31mWrite Error: Empty image matrix!\x1B[0m\n";
        return false;
    }

    int countRowsY = int(imageMatrix.size());
    int countColumnsX = int(imageMatrix.front().size());

    std::ofstream out(outputFile, std::ios::binary);
    if (!out.is_open()) {
        std::wcerr << L"\x1B[31mWrite Error: Failed to open output file: " << outputFile.wstring() << L"\x1B[0m\n";
        return false;
    }

    uint32_t rowSize = (countColumnsX * 3 + 3) & ~3;
    uint32_t fileSize = 54 + rowSize * countRowsY;

    uint8_t header[] = {
        'B', 'M', (uint8_t)(fileSize), (uint8_t)(fileSize >> 8), (uint8_t)(fileSize >> 16), (uint8_t)(fileSize >> 24),
        0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0,
        (uint8_t)(countColumnsX), (uint8_t)(countColumnsX >> 8), (uint8_t)(countColumnsX >> 16), (uint8_t)(countColumnsX >> 24),
        (uint8_t)(-countRowsY), (uint8_t)(-countRowsY >> 8), (uint8_t)(-countRowsY >> 16), (uint8_t)(-countRowsY >> 24),
        1, 0, 24, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    out.write(reinterpret_cast<const char*>(header), 54);

    for (int y = 0; y < countRowsY; y++) {
        std::vector<uint8_t> rowBuffer(rowSize, 0);
        for (int x = 0; x < countColumnsX; x++) {
            RGB color = GetColorFromPalette(imageMatrix.at(y).at(x));
            rowBuffer.at(x * 3 + 0) = color.b;
            rowBuffer.at(x * 3 + 1) = color.g;
            rowBuffer.at(x * 3 + 2) = color.r;
        }
        out.write(reinterpret_cast<const char*>(rowBuffer.data()), rowSize);
    }
    out.close();
    return true;
}

bool ParseSoundHeader(const std::string& line, const fs::path& sourceTxtPath, fs::path& outSoundFilePath, std::string& errorMsg) {
    std::string lowerLine = ToLower(line);
    if (lowerLine.rfind("sound", 0) != 0) {
        errorMsg = "Video file must start with sound(...)!";
        return false;
    }

    size_t openParen = line.find('(');
    size_t closeParen = line.rfind(')');
    if (openParen == std::string::npos || closeParen == std::string::npos || closeParen < openParen) {
        errorMsg = "Invalid sound syntax! Expected sound(\x22...\x22) or sound(\x27...\x27).";
        return false;
    }

    std::string afterParen = Trim(line.substr(closeParen + 1));
    if (!afterParen.empty() && afterParen != ";") {
        errorMsg = "Unexpected characters after sound(...) declaration!";
        return false;
    }

    std::string inner = Trim(line.substr(openParen + 1, closeParen - openParen - 1));
    if (inner.length() < 2) {
        errorMsg = "Sound argument must be enclosed in quotes!";
        return false;
    }

    char quoteChar = inner.front();
    if ((quoteChar != '\x22' && quoteChar != '\x27') || inner.back() != quoteChar) {
        errorMsg = "Sound path must be wrapped in matching quotes!";
        return false;
    }

    std::string rawSoundUtf8 = inner.substr(1, inner.length() - 2);
    if (!rawSoundUtf8.empty()) {
        fs::path p = PathFromUtf8(rawSoundUtf8);
        if (!p.has_extension()) {
            errorMsg = "Sound file must include an extension (e.g., .mp3, .wav)!";
            return false;
        }
        if (p.is_relative() && sourceTxtPath.has_parent_path()) {
            p = sourceTxtPath.parent_path() / p;
        }
        if (!fs::exists(p)) {
            errorMsg = "Sound file not found on disk: " + rawSoundUtf8;
            return false;
        }
        outSoundFilePath = fs::absolute(p);
    }
    else {
        outSoundFilePath.clear();
    }
    return true;
}
bool CompileAnimatedStream(const fs::path& inputFile, const fs::path& outputFile, const fs::path& ffmpegPath, int fps, bool isGifMode, bool forceHex) {
    if (ffmpegPath.empty() || !fs::exists(ffmpegPath)) {
        std::cerr << "\x1B[31mCompiler Error: Valid ffmpeg.exe path is required!\x1B[0m\n";
        return false;
    }

    std::ifstream file(inputFile);
    if (!file.good()) {
        std::wcerr << L"\x1B[31mCompiler Error: Source file not found! (" << inputFile.wstring() << L")\x1B[0m\n";
        return false;
    }

    fs::path tempDir = fs::temp_directory_path() / (L"buildimg_stream_" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(tempDir);

    IntMatrix currentFrame;
    fs::path soundPath;
    bool soundParsed = isGifMode;
    bool endOfFileMarkerReached = false;
    std::string line;
    int lineNumber = 0;

    size_t frameCount = 0;
    size_t expectedHeight = 0;
    size_t expectedWidth = 0;
    constexpr size_t BUF_SIZE = 64;

    std::cout << "\n";

    while (std::getline(file, line)) {
        lineNumber++;
        size_t commentPos = line.find("//");
        if (commentPos != std::string::npos) line = line.substr(0, commentPos);
        line = Trim(line);
        if (line.empty()) continue;

        if (endOfFileMarkerReached) {
            fs::remove_all(tempDir);
            std::cerr << "\n\x1B[31mSyntax Error [Line " << lineNumber << "]: Code discovered after closing dot '.'!\x1B[0m\n";
            return false;
        }

        if (!soundParsed) {
            std::string err;
            if (!ParseSoundHeader(line, inputFile, soundPath, err)) {
                fs::remove_all(tempDir);
                std::cerr << "\n\x1B[31mSyntax Error [Line " << lineNumber << "]: " << err << "\x1B[0m\n";
                return false;
            }
            soundParsed = true;
            continue;
        }

        bool isFrameEnd = false;
        if (line.size() >= 2 && line.substr(line.size() - 2) == "};") {
            isFrameEnd = true;
            line.erase(line.size() - 2);
            line = Trim(line);
        }
        else if (line.back() == '.') {
            endOfFileMarkerReached = true;
            line.pop_back();
            line = Trim(line);
        }

        if (!line.empty()) {
            for (char ch : line) {
                unsigned char uch = (unsigned char)(ch);
                if (!std::isdigit(uch) && ch != ',' && ch != ' ' && ch != '\t' && ch != '\r' &&
                    ch != 'x' && ch != 'X' && !std::isxdigit(uch)) {
                    fs::remove_all(tempDir);
                    std::cerr << "\n\x1B[31mSyntax Error [Line " << lineNumber << "]: Illegal character '" << ch << "'!\x1B[0m\n";
                    return false;
                }
            }
            IntRow currentRow;
            std::stringstream ss(line);
            std::string token;
            while (std::getline(ss, token, ',')) {
                int val = ParseToken(token, forceHex);
                if (val != -1) {
                    if (val < 0 || val > 255) {
                        fs::remove_all(tempDir);
                        std::cerr << "\n\x1B[31mValue Error [Line " << lineNumber << "]: Value " << val << " out of range (0..255 / 00..FF)!\x1B[0m\n";
                        return false;
                    }
                    if (val > 200) val = 200;
                    currentRow.push_back(val);
                }
            }
            if (!currentRow.empty()) {
                currentFrame.push_back(currentRow);
            }
        }

        if (isFrameEnd || endOfFileMarkerReached) {
            if (currentFrame.empty()) {
                fs::remove_all(tempDir);
                std::cerr << "\n\x1B[31mSyntax Error [Line " << lineNumber << "]: Empty frame detected!\x1B[0m\n";
                return false;
            }
            if (frameCount == 0) {
                expectedHeight = currentFrame.size();
                expectedWidth = currentFrame.front().size();
            }
            if (currentFrame.size() != expectedHeight) {
                fs::remove_all(tempDir);
                std::cerr << "\n\x1B[31mLinker Error: Frame " << frameCount + 1 << " height mismatch (Got: " << currentFrame.size() << ", Expected: " << expectedHeight << ")!\x1B[0m\n";
                return false;
            }
            for (size_t r = 0; r < currentFrame.size(); r++) {
                if (currentFrame.at(r).size() != expectedWidth) {
                    fs::remove_all(tempDir);
                    std::cerr << "\n\x1B[31mLinker Error: Frame " << frameCount + 1 << ", Row " << r + 1 << " width mismatch (Got: " << currentFrame.at(r).size() << ", Expected: " << expectedWidth << ")!\x1B[0m\n";
                    return false;
                }
            }

            char frameName[BUF_SIZE];
            snprintf(frameName, BUF_SIZE, "frame_%06zu.bmp", frameCount);
            fs::path framePath = tempDir / frameName;
            if (!WriteBMP(framePath, currentFrame)) {
                fs::remove_all(tempDir);
                return false;
            }
            frameCount++;
            currentFrame.clear();
            if (frameCount % 10 == 0 || endOfFileMarkerReached) {
                std::cout << "\rRendered frames: " << frameCount << "... ";
                std::cout.flush();
            }
        }
    }
    file.close();
    std::cout << "\n";

    if (!soundParsed) {
        fs::remove_all(tempDir);
        std::cerr << "\x1B[31mSyntax Error: Empty source file!\x1B[0m\n";
        return false;
    }
    if (!endOfFileMarkerReached) {
        fs::remove_all(tempDir);
        std::cerr << "\x1B[31mSyntax Error: Missing final dot '.' marker at the end of file!\x1B[0m\n";
        return false;
    }
    if (frameCount < 2) {
        fs::remove_all(tempDir);
        std::cerr << "\x1B[31mAnimation Error: At least 2 frames separated by '};' are required (Got: " << frameCount << ")!\x1B[0m\n";
        return false;
    }

    std::cout << (isGifMode ? "Encoding GIF via FFmpeg...\n" : "Encoding video via FFmpeg...\n");
    std::wstring inputPattern = (tempDir / L"frame_%06d.bmp").wstring();
    std::wstring absFfmpeg = fs::absolute(ffmpegPath).wstring();
    std::wstring q = L"\x22";

    std::wstringstream cmd;
    cmd << q << q << absFfmpeg << q << L" -y -loglevel error -framerate " << fps << L" -i " << q << inputPattern << q << L" ";
    if (isGifMode) {
        cmd << L"-vf " << q << L"split[s0][s1];[s0]palettegen[p];[s1][p]paletteuse" << q << L" -loop 0 ";
    }
    else {
        if (!soundPath.empty()) {
            cmd << L"-i " << q << soundPath.wstring() << q << L" ";
        }
        cmd << L"-vf " << q << L"pad=ceil(iw/2)*2:ceil(ih/2)*2" << q << L" -c:v libx264 -pix_fmt yuv420p ";
        if (!soundPath.empty()) {
            cmd << L"-c:a aac -shortest ";
        }
    }
    cmd << q << outputFile.wstring() << q << q;

    int ret = _wsystem(cmd.str().c_str());
    fs::remove_all(tempDir);

    if (ret != 0) {
        std::cerr << "\x1B[31mEncoder Error: FFmpeg failed with exit code " << ret << "!\x1B[0m\n";
        return false;
    }

    double durationSec = double(frameCount) / fps;
    std::wcout << L"\x1B[32m -> Compiled into " << (isGifMode ? L"GIF " : L"video ") << outputFile.filename().wstring()
        << L" (" << expectedWidth << L"x" << expectedHeight << L", "
        << frameCount << L" frames @ " << fps << L" FPS, " << durationSec << L"s";
    if (!isGifMode) {
        std::wcout << (soundPath.empty() ? L", no audio" : L", audio: " + soundPath.filename().wstring());
    }
    std::wcout << L")\x1B[0m\n";
    return true;
}
bool CompileSingleImage(const fs::path& inputFile, const fs::path& outputFile, bool forceHex) {
    std::ifstream file(inputFile);
    if (!file.good()) {
        std::wcerr << L"\x1B[31mCompiler Error: Source file not found! (" << inputFile.wstring() << L")\x1B[0m\n";
        return false;
    }

    IntMatrix imageMatrix;
    std::string line;
    int lineNumber = 0;
    bool endOfFileMarkerReached = false;
    int countRowsY = 0;
    int countColumnsX = 0;

    while (std::getline(file, line)) {
        lineNumber++;
        size_t commentPos = line.find("//");
        if (commentPos != std::string::npos) line = line.substr(0, commentPos);
        while (!line.empty() && std::isspace((unsigned char)(line.back()))) line.pop_back();
        if (line.empty()) continue;

        if (endOfFileMarkerReached) {
            std::cerr << "\x1B[31mSyntax Error [Line " << lineNumber << "]: Code discovered after closing dot '.'!\x1B[0m\n";
            return false;
        }
        if (line.back() == '.') {
            endOfFileMarkerReached = true;
            line.pop_back();
        }
        for (char ch : line) {
            unsigned char uch = (unsigned char)(ch);
            if (!std::isdigit(uch) && ch != ',' && ch != ' ' && ch != '\t' && ch != '\r' &&
                ch != 'x' && ch != 'X' && !std::isxdigit(uch)) {
                std::cerr << "\x1B[31mSyntax Error [Line " << lineNumber << "]: Illegal character '" << ch << "'!\x1B[0m\n";
                return false;
            }
        }
        IntRow currentRow;
        std::stringstream ss(line);
        std::string token;
        while (std::getline(ss, token, ',')) {
            int val = ParseToken(token, forceHex);
            if (val != -1) {
                if (val < 0 || val > 255) {
                    std::cerr << "\x1B[31mValue Error [Line " << lineNumber << "]: Value " << val << " out of range (0..255 / 00..FF)!\x1B[0m\n";
                    return false;
                }
                if (val > 200) val = 200;
                currentRow.push_back(val);
            }
        }
        if (!currentRow.empty()) {
            imageMatrix.push_back(currentRow);
            countRowsY++;
            if (int(currentRow.size()) > countColumnsX) countColumnsX = int(currentRow.size());
        }
    }
    file.close();

    if (!endOfFileMarkerReached) {
        std::cerr << "\x1B[31mSyntax Error: Missing final dot '.' marker!\x1B[0m\n";
        return false;
    }
    if (imageMatrix.empty() || countColumnsX == 0) {
        std::cerr << "\x1B[31mSyntax Error: No pixel data found in file!\x1B[0m\n";
        return false;
    }

    for (int i = 0; i < countRowsY; i++) {
        if (int(imageMatrix.at(i).size()) != countColumnsX) {
            std::cerr << "\x1B[31mLinker Error: Row " << i + 1 << " columns mismatch (Got: " << imageMatrix.at(i).size() << ", Expected: " << countColumnsX << ")!\x1B[0m\n";
            return false;
        }
    }

    if (!WriteBMP(outputFile, imageMatrix)) return false;
    std::wcout << L"\x1B[32m -> " << inputFile.filename().wstring() << L" successfully compiled into " << outputFile.filename().wstring() << L" (" << countColumnsX << L"x" << countRowsY << L")\x1B[0m\n";
    return true;
}

int AskFpsInteractive() {
    std::cout << "Enter target FPS [default 60]: ";
    std::wstring fpsInput;
    std::getline(std::wcin, fpsInput);
    if (fpsInput.empty()) return 60;
    try {
        int val = std::stoi(fpsInput);
        return (val > 0 && val <= 240) ? val : 60;
    }
    catch (...) {
        return 60;
    }
}
int main() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    if (hOut != INVALID_HANDLE_VALUE && GetConsoleMode(hOut, &dwMode)) {
        dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        SetConsoleMode(hOut, dwMode);
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    if (argc < 2) {
        ShowHelp();
        LocalFree(argv);
        return 0;
    }

    for (int i = 1; i < argc; i++) {
        std::wstring arg = argv[i];
        if (arg == L"-h" || arg == L"--help" || arg == L"help") {
            ShowHelp();
            LocalFree(argv);
            return 0;
        }
    }

    std::wstring firstArg = *(argv + 1);
    if (argc == 2 && !firstArg.empty() && firstArg.front() != L'-') {
        fs::path inputPath(firstArg);
        if (!fs::exists(inputPath)) {
            std::wcerr << L"\x1B[31mError: File not found: " << inputPath.wstring() << L"\x1B[0m\n";
            PauseIfInteractive(true);
            LocalFree(argv);
            return 1;
        }

        std::cout << "=========================================\n";
        std::cout << " [BUILDIMAGE v4.6 - DRAG & DROP MODE]\n";
        std::cout << "=========================================\n";
        std::wcout << L"Source file: " << inputPath.filename().wstring() << L"\n";

        DetectedFileType detectedType = DetectTxtContentType(inputPath);
        if (detectedType == TYPE_UNKNOWN) {
            std::cerr << "\x1B[31mError: Could not recognize file structure (empty or invalid syntax).\x1B[0m\n";
            PauseIfInteractive(true);
            LocalFree(argv);
            return 1;
        }

        if (detectedType == TYPE_IMAGE) {
            std::cout << "Detected:    Static Image (.bmp)\n\n";
            fs::path outBmp = inputPath;
            outBmp.replace_extension(L".bmp");
            CompileSingleImage(inputPath, outBmp, false);
            PauseIfInteractive(true);
            LocalFree(argv);
            return 0;
        }

        fs::path ffmpegPath = ResolveFFmpegPath(L"", true);
        if (ffmpegPath.empty()) {
            std::cerr << "\x1B[31mError: FFmpeg is required to compile animations/videos.\x1B[0m\n";
            PauseIfInteractive(true);
            LocalFree(argv);
            return 1;
        }

        if (detectedType == TYPE_VIDEO) {
            std::cout << "Detected:    Video Stream (with sound header)\n";
            int fps = AskFpsInteractive();
            fs::path outMp4 = inputPath;
            outMp4.replace_extension(L".mp4");
            CompileAnimatedStream(inputPath, outMp4, ffmpegPath, fps, false, false);
        }
        else if (detectedType == TYPE_GIF_ANIM) {
            std::cout << "Detected:    Multi-frame Animation\n";
            std::cout << "Choose output format:\n";
            std::cout << "  1 - GIF Animation (.gif) [default]\n";
            std::cout << "  2 - MP4 Video (.mp4)\n";
            std::cout << "Choice (1/2): ";
            std::wstring fmtChoice;
            std::getline(std::wcin, fmtChoice);
            bool asVideo = (!fmtChoice.empty() && fmtChoice.front() == L'2');

            int fps = AskFpsInteractive();
            fs::path outAnim = inputPath;
            outAnim.replace_extension(asVideo ? L".mp4" : L".gif");
            CompileAnimatedStream(inputPath, outAnim, ffmpegPath, fps, !asVideo, false);
        }

        PauseIfInteractive(true);
        LocalFree(argv);
        return 0;
    }

    std::wstring gifInputArg = L"";
    std::wstring originInputArg = L"";
    std::wstring buildOutputArg = L"";
    std::wstring ffmpegArg = L"";
    int fps = 60;
    bool forceHex = false;

    for (int i = 1; i < argc; i++) {
        std::wstring arg = argv[i];
        if (arg == L"-g" && i + 1 < argc) gifInputArg = argv[++i];
        else if (arg == L"-o" && i + 1 < argc) originInputArg = argv[++i];
        else if (arg == L"-b" && i + 1 < argc) buildOutputArg = argv[++i];
        else if (arg == L"-f" && i + 1 < argc) ffmpegArg = argv[++i];
        else if (arg == L"-hex" || arg == L"--hex") forceHex = true;
        else if (arg == L"-fps" && i + 1 < argc) {
            try {
                fps = std::stoi(argv[++i]);
                if (fps <= 0) fps = 60;
            }
            catch (...) { fps = 60; }
        }
    }

    if (!gifInputArg.empty()) {
        if (originInputArg.empty()) {
            std::cerr << "\x1B[31mCompiler Error: Output GIF file (-o) missing! Usage: BuildImage.exe -g input.txt -o output.gif\x1B[0m\n";
            LocalFree(argv);
            return 1;
        }
        auto inputFiles = SplitByComma(gifInputArg);
        auto outputFiles = SplitByComma(originInputArg);
        if (inputFiles.size() != outputFiles.size()) {
            std::cerr << "\x1B[31mBatch Error: Files count mismatch!\x1B[0m\n";
            LocalFree(argv);
            return 1;
        }
        fs::path ffmpegPath = ResolveFFmpegPath(ffmpegArg, false);
        std::cout << "[GIF Batch Mode v4.6" << (forceHex ? " | HEX" : "") << "] Starting compilation for " << inputFiles.size() << " files...\n\n";
        int successCount = 0;
        for (size_t i = 0; i < inputFiles.size(); i++) {
            int percent = int(((i + 1) * 100) / inputFiles.size());
            std::cout << "Processing: [" << percent << "%] ";
            if (CompileAnimatedStream(inputFiles.at(i), outputFiles.at(i), ffmpegPath, fps, true, forceHex)) {
                successCount++;
            }
        }
        std::cout << "\n\x1B[32mBATCH COMPLETE: " << successCount << " of " << inputFiles.size() << " GIFs compiled successfully.\x1B[0m\n";
        LocalFree(argv);
        return 0;
    }

    if (originInputArg.empty() || buildOutputArg.empty()) {
        std::cerr << "\x1B[31mCompiler Error: Input (-o) or output (-b) specifications missing.\x1B[0m\n";
        LocalFree(argv);
        return 1;
    }

    auto inputFiles = SplitByComma(originInputArg);
    auto outputFiles = SplitByComma(buildOutputArg);
    if (inputFiles.size() != outputFiles.size()) {
        std::cerr << "\x1B[31mBatch Error: Files count mismatch!\x1B[0m\n";
        std::cerr << "\x1B[33mYou specified " << inputFiles.size() << " input files (-o) but " << outputFiles.size() << " output names (-b).\x1B[0m\n";
        LocalFree(argv);
        return 1;
    }

    fs::path ffmpegPath = ResolveFFmpegPath(ffmpegArg, false);
    std::cout << "[Batch Mode v4.6" << (forceHex ? " | HEX" : "") << "] Starting compilation for " << inputFiles.size() << " files...\n\n";
    int successCount = 0;
    for (size_t i = 0; i < inputFiles.size(); i++) {
        int percent = int(((i + 1) * 100) / inputFiles.size());
        std::cout << "Processing: [" << percent << "%] ";
        fs::path inP(inputFiles.at(i));
        fs::path outP(outputFiles.at(i));
        std::string ext = ToLower(outP.extension().string());
        bool ok = false;
        if (ext == ".bmp") {
            ok = CompileSingleImage(inP, outP, forceHex);
        }
        else {
            ok = CompileAnimatedStream(inP, outP, ffmpegPath, fps, false, forceHex);
        }
        if (ok) successCount++;
    }
    std::cout << "\n\x1B[32mBATCH COMPLETE: " << successCount << " of " << inputFiles.size() << " targets compiled successfully.\x1B[0m\n";
    LocalFree(argv);
    return 0;
}

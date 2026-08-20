#include <windows.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <fstream>
#include <cstdint>
#include <iostream>
#include <algorithm>

using namespace Gdiplus;

// --- ID3 Utils ---
uint32_t to_synchsafe(uint32_t size) {
    return ((size & 0x0FE00000) << 3) | ((size & 0x001FC000) << 2) | ((size & 0x00003F80) << 1) | (size & 0x0000007F);
}

uint32_t from_synchsafe(uint32_t size) {
    return ((size & 0x7F000000) >> 3) | ((size & 0x007F0000) >> 2) | ((size & 0x00007F00) >> 1) | (size & 0x0000007F);
}

void write_int32(std::vector<uint8_t>& out, uint32_t val) {
    out.push_back((val >> 24) & 0xFF); out.push_back((val >> 16) & 0xFF);
    out.push_back((val >> 8) & 0xFF); out.push_back(val & 0xFF);
}

uint32_t read_int32(const uint8_t* data) {
    return (data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
}

std::wstring parse_id3_text(const uint8_t* payload, size_t size) {
    if (size < 2) return L"";
    uint8_t encoding = payload[0];
    if (encoding == 0 || encoding == 3) { // ISO or UTF-8 (mostly ascii compatible for basic tags)
        std::string s((const char*)payload + 1, size - 1);
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, NULL, 0);
        std::wstring ws(len, 0);
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &ws[0], len);
        if(!ws.empty() && ws.back() == L'\0') ws.pop_back();
        return ws;
    } else if (encoding == 1) { // UTF-16 with BOM
        if (size >= 3) {
            std::wstring ws;
            // Assuming Little Endian for Windows typically if BOM is FFFE, but let's just do a direct cast
            // ID3v2 specifies BOM. 
            bool le = (payload[1] == 0xFF && payload[2] == 0xFE);
            for (size_t i = 3; i + 1 < size; i += 2) {
                wchar_t c = le ? (payload[i] | (payload[i+1] << 8)) : ((payload[i] << 8) | payload[i+1]);
                if (c == 0) break;
                ws.push_back(c);
            }
            return ws;
        }
    }
    return L"";
}

void add_text_frame(std::vector<uint8_t>& frames, const std::string& id, const std::wstring& text) {
    if (text.empty()) return;
    std::vector<uint8_t> payload;
    payload.push_back(0x01); // UTF-16 with BOM
    payload.push_back(0xFF); payload.push_back(0xFE); // BOM LE
    for (wchar_t c : text) {
        payload.push_back(c & 0xFF);
        payload.push_back((c >> 8) & 0xFF);
    }
    for (int i = 0; i < 4; ++i) frames.push_back(id[i]);
    write_int32(frames, payload.size());
    frames.push_back(0x00); frames.push_back(0x00);
    frames.insert(frames.end(), payload.begin(), payload.end());
}

void add_apic_frame(std::vector<uint8_t>& frames, const std::wstring& image_path) {
    if (image_path.empty()) return;
    std::ifstream file(image_path.c_str(), std::ios::binary);
    if (!file) return;
    std::vector<uint8_t> img_data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    
    std::vector<uint8_t> payload;
    payload.push_back(0x00); // Encoding ISO for mime
    std::string mime = "image/jpeg";
    if (image_path.find(L".png") != std::wstring::npos || image_path.find(L".PNG") != std::wstring::npos) mime = "image/png";
    for (char c : mime) payload.push_back(c);
    payload.push_back(0x00);
    payload.push_back(0x03); // Front cover
    payload.push_back(0x00); // Description (empty string)
    payload.insert(payload.end(), img_data.begin(), img_data.end());
    
    frames.push_back('A'); frames.push_back('P'); frames.push_back('I'); frames.push_back('C');
    write_int32(frames, payload.size());
    frames.push_back(0x00); frames.push_back(0x00);
    frames.insert(frames.end(), payload.begin(), payload.end());
}

bool process_file(const std::wstring& filepath, const std::wstring& title, const std::wstring& artist, 
                 const std::wstring& album, const std::wstring& year, const std::wstring& genre, 
                 const std::wstring& track, const std::wstring& cover) {
    std::ifstream file(filepath.c_str(), std::ios::binary);
    if (!file) return false;
    
    char header[10];
    if (file.read(header, 10)) {
        if (header[0] == 'I' && header[1] == 'D' && header[2] == '3') {
            uint32_t size = from_synchsafe(read_int32((uint8_t*)header + 6));
            file.seekg(10 + size, std::ios::beg);
        } else {
            file.seekg(0, std::ios::beg);
        }
    } else file.seekg(0, std::ios::beg);
    
    std::vector<uint8_t> audio_data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    
    std::vector<uint8_t> frames;
    add_text_frame(frames, "TIT2", title);
    add_text_frame(frames, "TPE1", artist);
    add_text_frame(frames, "TALB", album);
    add_text_frame(frames, "TYER", year);
    add_text_frame(frames, "TCON", genre);
    add_text_frame(frames, "TRCK", track);
    add_apic_frame(frames, cover);
    
    if (frames.empty()) return true;
    
    std::ofstream out(filepath.c_str(), std::ios::binary);
    if (!out) return false;
    
    out.write("ID3", 3);
    out.put(0x03); out.put(0x00); out.put(0x00);
    uint32_t synchsafe_size = to_synchsafe(frames.size());
    out.put((synchsafe_size >> 24) & 0xFF); out.put((synchsafe_size >> 16) & 0xFF);
    out.put((synchsafe_size >> 8) & 0xFF); out.put(synchsafe_size & 0xFF);
    out.write(reinterpret_cast<const char*>(frames.data()), frames.size());
    out.write(reinterpret_cast<const char*>(audio_data.data()), audio_data.size());
    return true;
}

// GUI Globals
HWND hMp3, hTitle, hArtist, hAlbum, hYear, hGenre, hTrack;
Image* currentImage = nullptr;
std::wstring currentImagePath = L"";

HBRUSH hbrBkgnd = CreateSolidBrush(RGB(18, 18, 18));
HBRUSH hbrEdit = CreateSolidBrush(RGB(35, 35, 35));
HFONT hFont, hFontBold;

void UpdateImage(const std::wstring& path, HWND hwnd) {
    if (currentImage) {
        delete currentImage;
        currentImage = nullptr;
    }
    currentImagePath = path;
    if (!path.empty()) {
        currentImage = new Image(path.c_str());
    }
    InvalidateRect(hwnd, NULL, TRUE);
}

void ParseAndFillExisting(const std::wstring& filepath) {
    std::ifstream file(filepath.c_str(), std::ios::binary);
    if (!file) return;
    
    char header[10];
    if (file.read(header, 10)) {
        if (header[0] == 'I' && header[1] == 'D' && header[2] == '3') {
            uint32_t tag_size = from_synchsafe(read_int32((uint8_t*)header + 6));
            std::vector<uint8_t> tag(tag_size);
            if (file.read((char*)tag.data(), tag_size)) {
                size_t offset = 0;
                while (offset + 10 <= tag_size) {
                    std::string frame_id((char*)tag.data() + offset, 4);
                    if (frame_id[0] == 0) break; // Padding
                    uint32_t frame_size = read_int32(tag.data() + offset + 4);
                    offset += 10;
                    if (offset + frame_size > tag_size) break;
                    
                    if (frame_id == "TIT2") SetWindowTextW(hTitle, parse_id3_text(tag.data() + offset, frame_size).c_str());
                    if (frame_id == "TPE1") SetWindowTextW(hArtist, parse_id3_text(tag.data() + offset, frame_size).c_str());
                    if (frame_id == "TALB") SetWindowTextW(hAlbum, parse_id3_text(tag.data() + offset, frame_size).c_str());
                    if (frame_id == "TYER" || frame_id == "TDRC") SetWindowTextW(hYear, parse_id3_text(tag.data() + offset, frame_size).c_str());
                    if (frame_id == "TCON") SetWindowTextW(hGenre, parse_id3_text(tag.data() + offset, frame_size).c_str());
                    if (frame_id == "TRCK") SetWindowTextW(hTrack, parse_id3_text(tag.data() + offset, frame_size).c_str());
                    
                    offset += frame_size;
                }
            }
        }
    }
}

HWND CreateDarkEdit(HWND parent, int x, int y, int w, int h) {
    HWND hEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_BORDER, x, y, w, h, parent, NULL, NULL, NULL);
    SendMessage(hEdit, WM_SETFONT, (WPARAM)hFont, TRUE);
    return hEdit;
}

HWND CreateDarkStatic(HWND parent, const wchar_t* text, int x, int y, int w, int h) {
    HWND hStatic = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, w, h, parent, NULL, NULL, NULL);
    SendMessage(hStatic, WM_SETFONT, (WPARAM)hFont, TRUE);
    return hStatic;
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
        case WM_CREATE: {
            hFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            hFontBold = CreateFontW(18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

            CreateDarkStatic(hwnd, L"Title:", 240, 20, 60, 20);
            hTitle = CreateDarkEdit(hwnd, 310, 20, 350, 25);
            
            CreateDarkStatic(hwnd, L"Artist:", 240, 55, 60, 20);
            hArtist = CreateDarkEdit(hwnd, 310, 55, 350, 25);
            
            CreateDarkStatic(hwnd, L"Album:", 240, 90, 60, 20);
            hAlbum = CreateDarkEdit(hwnd, 310, 90, 350, 25);
            
            CreateDarkStatic(hwnd, L"Year:", 240, 125, 60, 20);
            hYear = CreateDarkEdit(hwnd, 310, 125, 160, 25);
            
            CreateDarkStatic(hwnd, L"Track:", 500, 125, 50, 20);
            hTrack = CreateDarkEdit(hwnd, 550, 125, 110, 25);
            
            CreateDarkStatic(hwnd, L"Genre:", 240, 160, 60, 20);
            hGenre = CreateDarkEdit(hwnd, 310, 160, 350, 25);

            CreateDarkStatic(hwnd, L"MP3 File (Drop here):", 20, 225, 200, 20);
            hMp3 = CreateDarkEdit(hwnd, 20, 250, 640, 25);
            
            HWND hBtn = CreateWindowExW(0, L"BUTTON", L"Save Metadata", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 20, 290, 640, 45, hwnd, (HMENU)1, NULL, NULL);
            SendMessage(hBtn, WM_SETFONT, (WPARAM)hFontBold, TRUE);

            DragAcceptFiles(hwnd, TRUE);
            break;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(230, 230, 230));
            SetBkColor(hdc, RGB(35, 35, 35));
            return (INT_PTR)hbrEdit;
        }
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(180, 180, 180));
            SetBkColor(hdc, RGB(18, 18, 18));
            return (INT_PTR)hbrBkgnd;
        }
        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, hbrBkgnd);
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            
            // Draw Album Art Box
            Graphics graphics(hdc);
            Pen pen(Color(255, 60, 60, 60), 2);
            graphics.DrawRectangle(&pen, 20, 20, 200, 200);
            
            if (currentImage && currentImage->GetLastStatus() == Ok) {
                // Keep aspect ratio & center
                UINT w = currentImage->GetWidth();
                UINT h = currentImage->GetHeight();
                float ratio = std::min(200.0f / w, 200.0f / h);
                UINT drawW = w * ratio;
                UINT drawH = h * ratio;
                UINT x = 20 + (200 - drawW) / 2;
                UINT y = 20 + (200 - drawH) / 2;
                graphics.DrawImage(currentImage, (INT)x, (INT)y, (INT)drawW, (INT)drawH);
            } else {
                SolidBrush textBrush(Color(255, 100, 100, 100));
                Font myFont(L"Segoe UI", 12);
                StringFormat format;
                format.SetAlignment(StringAlignmentCenter);
                format.SetLineAlignment(StringAlignmentCenter);
                RectF layoutRect(20.0f, 20.0f, 200.0f, 200.0f);
                graphics.DrawString(L"Drop Cover Art\nHere", -1, &myFont, layoutRect, &format, &textBrush);
            }
            
            EndPaint(hwnd, &ps);
            break;
        }
        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT pdis = (LPDRAWITEMSTRUCT)lParam;
            if (pdis->CtlID == 1) { // Save button
                HBRUSH btnBrush = CreateSolidBrush(RGB(29, 185, 84)); // Spotify green
                if (pdis->itemState & ODS_SELECTED) {
                    btnBrush = CreateSolidBrush(RGB(24, 150, 68));
                }
                FillRect(pdis->hDC, &pdis->rcItem, btnBrush);
                DeleteObject(btnBrush);
                
                SetBkMode(pdis->hDC, TRANSPARENT);
                SetTextColor(pdis->hDC, RGB(255, 255, 255));
                SelectObject(pdis->hDC, hFontBold);
                DrawTextW(pdis->hDC, L"Save Metadata", -1, &pdis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            }
            break;
        }
        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wParam;
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);
            if (count > 0) {
                wchar_t filepath[MAX_PATH];
                DragQueryFileW(hDrop, 0, filepath, MAX_PATH);
                std::wstring path(filepath);
                
                if (path.length() > 4) {
                    std::wstring ext = path.substr(path.length() - 4);
                    if (wcsicmp(ext.c_str(), L".mp3") == 0) {
                        SetWindowTextW(hMp3, filepath);
                        // Auto load tags
                        ParseAndFillExisting(filepath);
                    } else if (wcsicmp(ext.c_str(), L".jpg") == 0 || wcsicmp(ext.c_str(), L".png") == 0 || wcsicmp(path.substr(path.length() - 5).c_str(), L".jpeg") == 0) {
                        UpdateImage(path, hwnd);
                    }
                }
            }
            DragFinish(hDrop);
            break;
        }
        case WM_COMMAND: {
            if (LOWORD(wParam) == 1) {
                wchar_t mp3[MAX_PATH], tit[256], art[256], alb[256], yr[256], gen[256], trk[256];
                GetWindowTextW(hMp3, mp3, MAX_PATH);
                GetWindowTextW(hTitle, tit, 256);
                GetWindowTextW(hArtist, art, 256);
                GetWindowTextW(hAlbum, alb, 256);
                GetWindowTextW(hYear, yr, 256);
                GetWindowTextW(hGenre, gen, 256);
                GetWindowTextW(hTrack, trk, 256);
                
                if (wcslen(mp3) == 0) {
                    MessageBoxW(hwnd, L"Please drag and drop an MP3 file first!", L"Error", MB_ICONERROR);
                    break;
                }
                
                if (process_file(mp3, tit, art, alb, yr, gen, trk, currentImagePath)) {
                    MessageBoxW(hwnd, L"Metadata updated successfully!", L"Success", MB_ICONINFORMATION);
                } else {
                    MessageBoxW(hwnd, L"Failed to update metadata. File might be in use.", L"Error", MB_ICONERROR);
                }
            }
            break;
        }
        case WM_DESTROY: {
            if (currentImage) delete currentImage;
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    const wchar_t CLASS_NAME[] = L"DarkMP3TaggerClass";
    WNDCLASSW wc = { };
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = hbrBkgnd;
    RegisterClassW(&wc);
    
    HWND hwnd = CreateWindowExW(
        0, CLASS_NAME, L"Antigravity Tagger Pro", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 700, 395,
        NULL, NULL, hInstance, NULL
    );
    
    if (hwnd == NULL) return 0;
    ShowWindow(hwnd, nCmdShow);
    
    MSG msg = { };
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    
    GdiplusShutdown(gdiplusToken);
    return 0;
}

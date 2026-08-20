# MP3Tagger

A simple, lightweight, and modern C++ Win32 GUI application to edit MP3 ID3v2 metadata.

## Features
- **Dark Theme:** Sleek native Win32 dark UI.
- **Cover Art Preview:** Drag and drop an image (JPG/PNG) to see a live preview.
- **Drag & Drop:** Simply drop your `.mp3` file and your cover art directly into the window.
- **Smart Loading:** Automatically reads and parses existing ID3v2 tags (Title, Artist, Album, Year, Genre, Track) when an MP3 is loaded.
- **No External Dependencies:** Built with pure Win32 API and GDI+.

## How to use
1. Run `MP3Tagger.exe`.
2. Drag and drop an MP3 file into the window.
3. Drag and drop an image file (JPG/PNG) to set the cover art.
4. Edit the text fields as desired.
5. Click **Save Metadata**.

## Building from source
This project is compiled using MinGW (g++). A simple build script is provided.

### Prerequisites
- MinGW (GCC) installed and added to your system PATH.

### Compile
Run the included `build.bat` script, or use the following command:
```cmd
g++ -O3 -mwindows -o MP3Tagger.exe beautiful_tagger.cpp -lgdi32 -lcomdlg32 -lole32 -lgdiplus
```

## License
MIT License

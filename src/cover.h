#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <map>
#include <vector>
#include <memory>
#include <functional>

namespace books {
struct BookDetails {
    std::wstring title, author, publisher;
    unsigned pages = 0;
    bool savedPageCount = false;
};
// One open document per selection, shared by the preview and reader MTA workers.
struct PdfSession;
std::shared_ptr<PdfSession> newPdfSession();
BookDetails loadBookDetails(const std::filesystem::path& file, unsigned knownPages=0) noexcept;
// Best-effort local thumbnail. Caller owns the returned bitmap; nullptr means no cover.
HBITMAP loadCover(const std::filesystem::path& epub, int width, int height) noexcept;
HBITMAP loadPdfPage(const std::filesystem::path& file, unsigned page, int width, int height, PdfSession* session=nullptr, unsigned* pages=nullptr) noexcept;
struct EpubResources {
    std::string package;
    std::string coverImage;
    std::map<std::string, std::vector<BYTE>> files;
};
std::shared_ptr<EpubResources> loadEpubResources(const std::filesystem::path& file, const std::function<bool()>& cancelled={}) noexcept;
}

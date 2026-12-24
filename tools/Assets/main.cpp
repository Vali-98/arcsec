#include "svg_renderer.h"
#include <fstream>
#include <map>
#include <iostream>
#include <cstdint>

namespace
{
void word(std::ostream &output, uint32_t value, unsigned count)
{
    for (unsigned index = 0; index < count; ++index)
        output.put(static_cast<char>(value >> (index * 8)));
}
} // namespace
int wmain(int count, wchar_t **args)
{
    auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    try
    {
        checkAsset(initialized, "Cannot initialize asset tool");
        if (count != 3)
            throw std::runtime_error("Usage: ArcsecAssets source.svg output-directory");
        {
            SvgRenderer renderer(args[1]);
            std::filesystem::path folder(args[2]);
            std::filesystem::create_directories(folder);
            std::map<unsigned, std::vector<char>> icons;
            for (unsigned size : {16, 24, 32, 48, 64, 128, 256, 512, 1024})
            {
                auto file = folder / (L"arcsec-" + std::to_wstring(size) + L".png");
                renderer.png(size, file);
                if (size <= 256)
                {
                    std::ifstream input(file, std::ios::binary);
                    icons[size] = std::vector<char>((std::istreambuf_iterator<char>(input)), {});
                }
            }
            std::ofstream output(folder / L"arcsec.ico", std::ios::binary);
            output.exceptions(std::ios::badbit | std::ios::failbit);
            word(output, 0, 2);
            word(output, 1, 2);
            word(output, static_cast<uint32_t>(icons.size()), 2);
            uint32_t offset = 6 + 16 * static_cast<uint32_t>(icons.size());
            for (const auto &[size, bytes] : icons)
            {
                word(output, size == 256 ? 0 : size, 1);
                word(output, size == 256 ? 0 : size, 1);
                word(output, 0, 2);
                word(output, 1, 2);
                word(output, 32, 2);
                word(output, static_cast<uint32_t>(bytes.size()), 4);
                word(output, offset, 4);
                offset += static_cast<uint32_t>(bytes.size());
            }
            for (const auto &[size, bytes] : icons)
            {
                (void)size;
                output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            }
            output.close();
            auto iconset = folder / L"Arcsec.iconset";
            std::filesystem::create_directories(iconset);
            for (unsigned size : {16, 32, 128, 256, 512})
                for (unsigned scale : {1, 2})
                {
                    auto name = L"icon_" + std::to_wstring(size) + L"x" + std::to_wstring(size) +
                                (scale == 2 ? L"@2x" : L"") + L".png";
                    std::filesystem::copy_file(
                        folder / (L"arcsec-" + std::to_wstring(size * scale) + L".png"), iconset / name,
                        std::filesystem::copy_options::overwrite_existing);
                }
        }
        CoUninitialize();
        std::cout << "Generated application icons from SVG\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
        std::cerr << error.what() << '\n';
        return 1;
    }
}

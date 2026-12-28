#include "Asset/XJPackagedAssetSource.h"
#include <spdlog/spdlog.h>

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        spdlog::error("Usage: XJPack <Resource> <new.xjpak>");
        return 2;
    }
    return XJ::XJPackagedAssetSource::Pack(argv[1], argv[2]) ? 0 : 1;
}
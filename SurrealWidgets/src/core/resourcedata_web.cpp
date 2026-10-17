
#include "surrealwidgets/core/resourcedata.h"
#include <stdexcept>
#include <vector>
#include <string>

// The browser has no system font files we can read, so the application's resource loader must supply them

std::vector<SingleFontData> ResourceData::LoadSystemFont()
{
	return ResourceLoader::Get()->LoadFont("system");
}

std::vector<SingleFontData> ResourceData::LoadMonospaceSystemFont()
{
	return ResourceLoader::Get()->LoadFont("monospace");
}

double ResourceData::GetSystemFontSize()
{
	return 11.0;
}

class ResourceLoaderWeb : public ResourceLoader
{
public:
	std::vector<SingleFontData> LoadFont(const std::string& name) override
	{
		throw std::runtime_error("No resource loader set for font " + name);
	}

	std::vector<uint8_t> ReadAllBytes(const std::string& filename) override
	{
		throw std::runtime_error("No resource loader set for " + filename);
	}
};

struct ResourceDefaultLoader
{
	ResourceDefaultLoader() { loader = std::make_unique<ResourceLoaderWeb>(); }
	std::unique_ptr<ResourceLoader> loader;
};

static std::unique_ptr<ResourceLoader>& GetLoader()
{
	static ResourceDefaultLoader loader;
	return loader.loader;
}

ResourceLoader* ResourceLoader::Get()
{
	return GetLoader().get();
}

void ResourceLoader::Set(std::unique_ptr<ResourceLoader> instance)
{
	GetLoader() = std::move(instance);
}

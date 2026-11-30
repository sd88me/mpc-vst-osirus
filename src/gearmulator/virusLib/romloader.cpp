#include "romloader.h"

#include <algorithm>

#include "midiFileToRomData.h"

#include "baseLib/filesystem.h"

namespace virusLib
{
	static constexpr uint32_t g_midiSizeMinABC = 500 * 1024;
	static constexpr uint32_t g_midiSizeMaxABC = 600 * 1024;

	static constexpr uint32_t g_binSizeTImin = 6 * 1024 * 1024;
	static constexpr uint32_t g_binSizeTImax = 9 * 1024 * 1024;

	std::vector<ROMFile> ROMLoader::findROMs(const DeviceModel _model/* = DeviceModel::ABC*/)
	{
		return findROMs(std::string(), _model);
	}

	std::vector<ROMFile> ROMLoader::findROMs(const DeviceModel _modelA, const DeviceModel _modelB)
	{
		auto roms = findROMs(_modelA);
		const auto romsB = findROMs(_modelB);
		if(!romsB.empty())
			roms.insert(roms.end(), romsB.begin(), romsB.end());

		return roms;
	}

	std::vector<ROMFile> ROMLoader::findROMs(const std::string& _path, const DeviceModel _model /*= DeviceModel::ABC*/)
	{
		std::vector<ROMFile> roms;
		visitROMs(_path, _model, [&roms](const CatalogEntry&, ROMFile&& _rom)
		{
			roms.emplace_back(std::move(_rom));
		});
		return roms;
	}

	std::vector<ROMLoader::CatalogEntry> ROMLoader::catalog(const std::string& _path, const DeviceModel _model)
	{
		std::vector<CatalogEntry> entries;
		visitROMs(_path, _model, [&entries](const CatalogEntry& _entry, ROMFile&&)
		{
			entries.push_back(_entry);
		});
		return entries;
	}

	ROMFile ROMLoader::loadROM(const CatalogEntry& _entry)
	{
		auto file = loadFile(_entry.filename);
		if(!file.isValid() || file.type == MidiPresets)
			return ROMFile::invalid();
		if(isABCFamily(_entry.model) && detectModel(file.data) != _entry.model)
			return ROMFile::invalid();
		return makeROM(std::move(file), _entry);
	}

	ROMFile ROMLoader::findROM(const DeviceModel _model/* = DeviceModel::ABC*/)
	{
		std::vector<ROMFile> results = findROMs(_model);
		return results.empty() ? ROMFile::invalid() : results.front();
	}

	ROMFile ROMLoader::findROM(const std::string& _filename, const DeviceModel _model/* = DeviceModel::ABC*/)
	{
		if(_filename.empty())
			return findROM(_model);

		const auto path = baseLib::filesystem::getPath(_filename);

		const std::vector<ROMFile> results = findROMs(path, _model);

		if(results.empty())
			return ROMFile::invalid();

		const auto requestedName = baseLib::filesystem::lowercase(_filename);

		for (const auto& result : results)
		{
			const auto name = baseLib::filesystem::lowercase(result.getFilename());
			if(name == requestedName)
				return result;
			if(baseLib::filesystem::getFilenameWithoutPath(name) == requestedName)
				return result;
		}
		return ROMFile::invalid();
	}

	ROMLoader::FileData ROMLoader::loadFile(const std::string& _name)
	{
		FileData data;
		data.filename = _name;

		if(!baseLib::filesystem::readFile(data.data, _name))
			return {};

		if(baseLib::filesystem::hasExtension(_name, ".bin"))
		{
			data.type = BinaryRom;
			return data;
		}

		if(!baseLib::filesystem::hasExtension(_name, ".mid"))
			return {};

		MidiFileToRomData midiLoader;
		if(!midiLoader.load(data.data, true))
			return {};

		data.data = std::move(midiLoader).getData();

		if(data.data.size() != (ROMFile::getRomSizeModelABC()>>1))
		{
			if(data.data.size() == 0x38000)
			{
				// Virus A midi OS update has $2000 less than all others
				data.data.resize(ROMFile::getRomSizeModelABC()>>1, 0xff);
			}
			else
			{
				return {};
			}
		}

		if(midiLoader.getFirstSector() == 0)
			data.type = MidiRom;
		else if(midiLoader.getFirstSector() == 8)
			data.type = MidiPresets;
		else
			return {};
		return data;
	}

	DeviceModel ROMLoader::detectModel(const std::vector<uint8_t>& _data)
	{
		// examples
		// A: (C)ACCESS [08-20-2001-16:58:54][v280g]
		// B: (C)ACCESS [12-23-2003-14:43:27][VB_490T]
		// C: (C)ACCESS [11-10-2003-12:15:42][vc_650b]

		const std::string key = "(C)ACCESS [";
		const auto result = std::search(_data.begin(), _data.end(), std::begin(key), std::end(key));
		if(result == _data.end())
			return DeviceModel::Invalid;

		const auto bracketOpen = std::find(result+static_cast<int32_t>(key.size())+1, _data.end(), '[');
		if(bracketOpen == _data.end())
			return DeviceModel::Invalid;

		const auto bracketClose = std::find(bracketOpen+1, _data.end(), ']');
		if(bracketClose == _data.end())
			return DeviceModel::Invalid;

		const auto versionString = baseLib::filesystem::lowercase(std::string(bracketOpen+1, bracketClose-1));

		const auto test = [&versionString](const char* _key)
		{
			return versionString.find(_key) == 0;
		};

		if(test("vb") || test("vcl") || test("vrt"))
			return DeviceModel::B;

		if(test("vc") || test("vr_6"))
			return DeviceModel::C;

		if(test("vr"))
			return DeviceModel::B;

		if(test("v2"))
			return DeviceModel::A;

		return DeviceModel::Invalid;
	}

	ROMFile ROMLoader::makeROM(FileData&& _file, const CatalogEntry& _entry)
	{
		if(!_entry.presetsFilename.empty())
		{
			auto presets = loadFile(_entry.presetsFilename);
			if(presets.type != MidiPresets)
				return ROMFile::invalid();

			_file.data.insert(_file.data.end(), presets.data.begin(), presets.data.end());
		}
		return ROMFile(std::move(_file.data), std::move(_file.filename), _entry.model);
	}

	void ROMLoader::visitROMs(const std::string& _path, const DeviceModel _model,
		const std::function<void(const CatalogEntry&, ROMFile&&)>& _visitor)
	{
		const auto abc = isABCFamily(_model);
		auto files = abc
			? findFiles(_path, ".bin", ROMFile::getRomSizeModelABC(), ROMFile::getRomSizeModelABC())
			: findFiles(_path, ".bin", g_binSizeTImin, g_binSizeTImax);

		std::vector<std::string> presets;
		if(abc)
		{
			// Identify MIDI companions up front, retaining paths only. Binary ROMs come first.
			for(const auto& path : findFiles(_path, ".mid", g_midiSizeMinABC, g_midiSizeMaxABC))
			{
				const auto file = loadFile(path);
				if(file.type == MidiPresets)
					presets.push_back(path);
				else if(file.type == MidiRom)
					files.push_back(path);
			}
		}

		size_t presetIndex = 0;
		for(const auto& path : files)
		{
			auto file = loadFile(path);
			if(!file.isValid() || file.type == MidiPresets)
				continue;
			const auto model = isTIFamily(_model) ? _model : detectModel(file.data);
			if(model == DeviceModel::Invalid)
				continue;

			CatalogEntry entry{path, {}, model};
			if(file.type == MidiRom && presetIndex < presets.size())
				entry.presetsFilename = presets[presetIndex];

			auto rom = makeROM(std::move(file), entry);
			if(!rom.isValid())
				continue;

			if(!entry.presetsFilename.empty() && presetIndex + 1 < presets.size())
				++presetIndex; // Reuse the final companion if more MIDI OS files remain.
			_visitor(entry, std::move(rom));
		}
	}
}

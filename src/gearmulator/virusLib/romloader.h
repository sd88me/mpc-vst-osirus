#pragma once

#include <functional>

#include "romfile.h"

#include "synthLib/romLoader.h"

namespace virusLib
{
	class ROMLoader : public synthLib::RomLoader
	{
	public:
		enum FileType
		{
			Invalid,
			BinaryRom,
			MidiRom,
			MidiPresets
		};

		struct FileData
		{
			std::string filename;
			FileType type = Invalid;
			std::vector<uint8_t> data;

			bool isValid() const { return type != Invalid && !data.empty(); }
		};

		struct CatalogEntry
		{
			std::string filename;
			std::string presetsFilename;
			DeviceModel model;
		};

		static std::vector<CatalogEntry> catalog(const std::string& _path, DeviceModel _model = DeviceModel::ABC,
			const std::function<bool()>& _cancelled = {});
		static ROMFile loadROM(const CatalogEntry& _entry);

		static std::vector<ROMFile> findROMs(DeviceModel _model = DeviceModel::ABC);
		static std::vector<ROMFile> findROMs(DeviceModel _modelA, DeviceModel _modelB);
		static std::vector<ROMFile> findROMs(const std::string& _path, DeviceModel _model = DeviceModel::ABC);
		static ROMFile findROM(DeviceModel _model = DeviceModel::ABC);
		static ROMFile findROM(const std::string& _filename, DeviceModel _model = DeviceModel::ABC);

		// A, B or C, from the version in an operating system
		static DeviceModel detectModel(const std::vector<uint8_t>& _data);

	private:
		static FileData loadFile(const std::string& _name);

		static ROMFile makeROM(FileData&& _file, const CatalogEntry& _entry);
		static void visitROMs(const std::string& _path, DeviceModel _model,
			const std::function<void(const CatalogEntry&, ROMFile&&)>& _visitor,
			const std::function<bool()>& _cancelled = {});
	};
}

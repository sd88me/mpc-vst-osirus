#pragma once

#include <vector>
#include <iostream>
#include <functional>
#include <cstdint>

#include "midiTypes.h"

namespace synthLib
{
	class MidiToSysex
	{
	public:
		static bool readFile(SysexBuffer& _sysexMessages, const char* _filename);
		static void splitMultipleSysex(SysexBufferList& _dst, const SysexBuffer& _src, bool _isMidiFileData = false);
		static void removeDuplicateFraming(SysexBuffer& _sysex);
		static bool extractSysexFromFile(SysexBufferList& _messages, const std::string& _filename);
		static bool extractSysexFromData(SysexBufferList& _messages, const SysexBuffer& _data);
		// The visitor sees at most _prefixSize bytes of each complete message. Return false to stop.
		static bool visitSysexFile(const std::string& _filename, size_t _prefixSize,
			const std::function<bool(const SysexBuffer&)>& _visitor);
	private:
		static bool checkChunk(FILE* hFile, const char* _pCompareChunk);
		static uint32_t getChunkLength(FILE* hFile);
		static int32_t readVarLen(FILE* hFile, int* _pNumBytesRead);
		static void readVarLen(uint32_t& _numBytesRead, uint32_t& _result, const uint8_t* _data, size_t _numBytes);
		static bool ignoreChunk(FILE* hFile);
	};
}

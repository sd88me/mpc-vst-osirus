#include "mmuhelper.h"

#ifndef __ANDROID__

#include "logging.h"

#ifdef _WIN32
#	define NOMINMAX
#	define NOSERVICE
#	define WIN32_LEAN_AND_MEAN
#	include <Windows.h>
#else
#	include <fcntl.h>
#	include <unistd.h>
#	include <sys/mman.h>
#	include <sys/stat.h>
#	include <sstream>
#	include <atomic>
#endif

namespace dsp56k
{
	MmuHelper::~MmuHelper()
	{
		releaseAll();
	}

	void MmuHelper::releaseAll()
	{
#ifdef __linux__
		// All replacements are inside the reservation. Release them and any
		// untouched portions in one call, even if construction stopped early.
		m_mappedRegions.clear();
#else
		// Unmap all mapped regions first, restoring individual placeholders
		while (!m_mappedRegions.empty())
		{
			auto* addr = m_mappedRegions.begin()->first;
			unmapRegion(addr);
		}
#endif

#ifdef _WIN32
		// After unmapping, each block is an independent placeholder created
		// by unmapRegion's VirtualAlloc2 call. VirtualFree(base, 0, MEM_RELEASE)
		// would only free the first one, leaking blocks 1..N. Coalesce them
		// back into a single placeholder first so the entire range can be
		// released at once.
		if (m_usePlaceholders && m_basePtr && m_basePtrSize)
			VirtualFree(m_basePtr, m_basePtrSize, MEM_RELEASE | MEM_COALESCE_PLACEHOLDERS);
#endif

		freeAddressRange();
		closeBackingStore();
	}

#ifdef _WIN32

	// ---- Placeholder API (Windows 10 1803+) ----
	// Loaded at runtime to maintain Win7/8 compatibility.
	// Eliminates the race condition in the legacy VirtualAlloc/VirtualFree/MapViewOfFileEx path.
	namespace
	{
		struct PlaceholderApi
		{
			decltype(&VirtualAlloc2) virtualAlloc2 = nullptr;
			decltype(&MapViewOfFile3) mapViewOfFile3 = nullptr;
			decltype(&UnmapViewOfFile2) unmapViewOfFile2 = nullptr;

			bool isSupported() const { return virtualAlloc2 != nullptr && mapViewOfFile3 != nullptr && unmapViewOfFile2 != nullptr; }

			static PlaceholderApi& instance()
			{
				static PlaceholderApi api;
				return api;
			}

		private:
			PlaceholderApi()
			{
				auto* hModule = GetModuleHandleW(L"kernelbase.dll");
				if (!hModule)
					return;

				virtualAlloc2 = reinterpret_cast<decltype(this->virtualAlloc2)>(GetProcAddress(hModule, "VirtualAlloc2"));
				mapViewOfFile3 = reinterpret_cast<decltype(this->mapViewOfFile3)>(GetProcAddress(hModule, "MapViewOfFile3"));
				unmapViewOfFile2 = reinterpret_cast<decltype(this->unmapViewOfFile2)>(GetProcAddress(hModule, "UnmapViewOfFile2"));

				if (isSupported())
					LOG("MmuHelper: Placeholder API available (VirtualAlloc2/MapViewOfFile3)");
			}
		};
	}

	// ---- MmuHelper Windows implementation ----

	uint8_t* MmuHelper::reserveAddressRange(const size_t _byteSize)
	{
		auto& api = PlaceholderApi::instance();

		if (api.isSupported())
		{
			auto* res = static_cast<uint8_t*>(api.virtualAlloc2(nullptr, nullptr, _byteSize, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0));
			if (res)
			{
				m_basePtr = res;
				m_basePtrSize = _byteSize;
				m_usePlaceholders = true;
				return res;
			}
			LOG("MmuHelper: VirtualAlloc2 with placeholder failed, falling back to legacy path");
		}

		// Legacy path
		auto* res = static_cast<uint8_t*>(VirtualAlloc(nullptr, _byteSize, MEM_RESERVE, PAGE_READWRITE));
		m_basePtr = res;
		m_basePtrSize = _byteSize;
		m_usePlaceholders = false;
		return res;
	}

	void MmuHelper::freeAddressRange()
	{
		if (m_basePtr == nullptr)
			return;
		VirtualFree(m_basePtr, 0, MEM_RELEASE);
		m_basePtr = nullptr;
		m_basePtrSize = 0;
	}

	bool MmuHelper::createBackingStore(const size_t _byteSize, const char*)
	{
		m_hBackingStore = CreateFileMapping(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(_byteSize), nullptr);
		if (m_hBackingStore == InvalidHandle)
		{
			LOG("MmuHelper: Failed to create file mapping");
			return false;
		}

		if (!m_usePlaceholders)
		{
			// Legacy path: free the reservation so MapViewOfFileEx can use those addresses.
			// This creates a race window where another thread could claim the address range.
			freeAddressRange();
		}

		return true;
	}

	void MmuHelper::closeBackingStore()
	{
		if (m_hBackingStore == InvalidHandle)
			return;
		CloseHandle(m_hBackingStore);
		m_hBackingStore = InvalidHandle;
	}

	void* MmuHelper::mapRegion(const size_t _backingByteOffset, const size_t _byteSize, void* _targetAddr, bool)
	{
		if (m_usePlaceholders)
		{
			// Split the placeholder at _targetAddr so we can replace just this portion.
			VirtualFree(_targetAddr, _byteSize, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);

			auto& api = PlaceholderApi::instance();
			auto* p = api.mapViewOfFile3(m_hBackingStore, nullptr, _targetAddr, _backingByteOffset, _byteSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0);
			if (p == _targetAddr)
			{
				m_mappedRegions.insert(std::make_pair(p, _byteSize));
				return p;
			}

			const auto err = GetLastError();
			LOG("MmuHelper: MapViewOfFile3 failed, err " << err);
			return nullptr;
		}

		// Legacy path
		auto* p = MapViewOfFileEx(m_hBackingStore, FILE_MAP_READ | FILE_MAP_WRITE, 0, static_cast<DWORD>(_backingByteOffset), _byteSize, _targetAddr);
		if (p == _targetAddr)
		{
			m_mappedRegions.insert(std::make_pair(p, _byteSize));
			return p;
		}

		const auto err = GetLastError();
		LOG("MmuHelper: Failed to create memory mapping, err " << err);
		return nullptr;
	}

	bool MmuHelper::unmapRegion(void* _addr)
	{
		const auto it = m_mappedRegions.find(_addr);
		if (it == m_mappedRegions.end())
			return false;

		m_mappedRegions.erase(it);

		if (m_usePlaceholders)
		{
			// Atomically unmap and restore the placeholder. The previous
			// two-step approach (UnmapViewOfFile + VirtualAlloc2) left a
			// window where the address was free and another thread could
			// claim it, causing MapViewOfFile3 to later fail with
			// ERROR_INVALID_ADDRESS.
			auto& api = PlaceholderApi::instance();
			return api.unmapViewOfFile2(GetCurrentProcess(), _addr, MEM_PRESERVE_PLACEHOLDER) != 0;
		}

		return UnmapViewOfFile(_addr) != 0;
	}

#else // Linux / macOS

	uint8_t* MmuHelper::reserveAddressRange(const size_t _byteSize)
	{
		auto* ptr = mmap(nullptr, _byteSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, InvalidHandle, 0);
		if (ptr == MAP_FAILED)
		{
			LOG("MmuHelper: mmap failed to reserve address range");
			return nullptr;
		}
		m_basePtr = reinterpret_cast<uint8_t*>(ptr);
		m_basePtrSize = _byteSize;
		return m_basePtr;
	}

	void MmuHelper::freeAddressRange()
	{
		if (m_basePtr == nullptr)
			return;
		// unmapRegion never leaves a hole, the whole range is still ours
		munmap(m_basePtr, m_basePtrSize);
		m_basePtr = nullptr;
		m_basePtrSize = 0;
	}

	bool MmuHelper::createBackingStore(const size_t _byteSize, const char* _prefix)
	{
		static std::atomic<uint32_t> g_uid{0};

		// The name is system-wide: 'this' separates instances within a process, the pid separates processes
		// that have an instance at the same address (always the case without ASLR, i.e. under a debugger).
		// Hex and a short prefix: macOS limits the name to 31 characters (PSHMNAMLEN), longer ones fail with ENAMETOOLONG
		std::stringstream name;
		name << _prefix << std::hex << getpid() << '_' << reinterpret_cast<uint64_t>(this) << '_' << g_uid++;
		const std::string na(name.str());

		int fd = shm_open(na.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
		if (fd == InvalidHandle)
		{
			LOG("MmuHelper: shm_open failed, err " << errno);
			return false;
		}
		shm_unlink(na.c_str());
		if (ftruncate(fd, static_cast<off_t>(_byteSize)))
		{
			LOG("MmuHelper: Failed to ftruncate to size of " << _byteSize);
			close(fd);
			return false;
		}

		m_hBackingStore = fd;
		return true;
	}

	void MmuHelper::closeBackingStore()
	{
		if (m_hBackingStore == InvalidHandle)
			return;
		if (close(m_hBackingStore))
			LOG("MmuHelper: Failed to close file descriptor " << m_hBackingStore);
		m_hBackingStore = InvalidHandle;
	}

	void* MmuHelper::mapRegion(const size_t _backingByteOffset, const size_t _byteSize, void* _targetAddr, const bool _scratch)
	{
		errno = 0;
		int protection = PROT_READ | PROT_WRITE;
#ifdef __linux__
		// A writable scratch view is faulted in by hosts using MCL_FUTURE.
		if (_scratch)
			protection = PROT_NONE;
#endif
		auto* p = mmap(_targetAddr, _byteSize, protection, MAP_SHARED | MAP_FIXED, m_hBackingStore, static_cast<off_t>(_backingByteOffset));
		if (p == _targetAddr)
		{
			if (!_scratch)
				mlock(p, _byteSize);
			m_mappedRegions.insert(std::make_pair(p, _byteSize));
			return p;
		}

		LOG("MmuHelper: Failed to create memory mapping, err " << errno << ", ptr=" << p << " but requested " << _targetAddr);
		return nullptr;
	}

#ifdef __linux__
	bool MmuHelper::makeSparseRangeAccessible(void* _addr, const size_t _byteSize)
	{
		// A host with MCL_FUTURE can mark PROT_NONE views as locked. Drop that
		// lock before mprotect, otherwise enabling access populates every alias.
		if (munlock(_addr, _byteSize) == 0 && mprotect(_addr, _byteSize, PROT_READ | PROT_WRITE) == 0)
			return true;
		LOG("MmuHelper: failed to enable sparse range, err " << errno);
		return false;
	}
#endif

	bool MmuHelper::unmapRegion(void* _addr)
	{
		const auto it = m_mappedRegions.find(_addr);
		if (it == m_mappedRegions.end())
		{
			LOG("MmuHelper: Failed to unmap memory, pointer not found");
			return false;
		}
		munlock(_addr, it->second);
		// Replace the mapping with a reservation instead of munmapping it. A munmap leaves a hole until the
		// next MAP_FIXED mapRegion, and an mmap on another thread (another DSP's JIT) can be placed into it.
		// The MAP_FIXED then silently overwrites that allocation. Same race as the Windows placeholder fix.
		const auto res = mmap(_addr, it->second, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, InvalidHandle, 0) == _addr;
		m_mappedRegions.erase(it);
		if (!res)
			LOG("MmuHelper: Failed to unmap memory, err " << errno);
		return res;
	}

#endif
}

#endif

#pragma once

#include <array>
#include <map>
#include <memory>
#include <vector>

#include "types.h"

namespace dsp56k
{
	class JitBlockRuntimeData;
	class Jit;

	struct JitCacheEntry
	{
		using SingleOpMap = std::map<uint64_t, JitBlockRuntimeData*>;
		using SingleOpMapIt = SingleOpMap::iterator;

		JitCacheEntry() = default;
		JitCacheEntry(const JitCacheEntry&) = delete;
		JitCacheEntry(JitCacheEntry&& _e) noexcept
		{
			block = _e.block;
			singleOpCache = _e.singleOpCache;
			_e.block = nullptr;
			_e.singleOpCache = nullptr;
		}

		JitCacheEntry& operator = (const JitCacheEntry&) = delete;
		JitCacheEntry& operator = (JitCacheEntry&&) = delete;

		~JitCacheEntry()
		{
			delete singleOpCache;
		}

		SingleOpMapIt findSingleOp(const uint64_t _key) const
		{
			if(!singleOpCache)
				return {};

			return singleOpCache->find(_key);
		}

		bool containsSingleOp(const uint64_t _key) const
		{
			return singleOpCache != nullptr && singleOpCache->find(_key) != singleOpCache->end();
		}

		void removeSingleOp(const SingleOpMapIt& _it)
		{
			if(!singleOpCache)
				return;
			singleOpCache->erase(_it);
		}

		void addSingleOp(const uint64_t _key, JitBlockRuntimeData* _block)
		{
			if(!singleOpCache)
				singleOpCache = new SingleOpMap();
			singleOpCache->insert(std::make_pair(_key, _block));
		}

		bool isValid(const SingleOpMapIt& _it) const
		{
			return singleOpCache != nullptr && _it != singleOpCache->end();
		}

		JitBlockRuntimeData* block = nullptr;
		SingleOpMap* singleOpCache = nullptr;
	};

	// Generated code needs a flat function table. C++ cache metadata can be
	// allocated in pages as code is first compiled.
	class JitCache
	{
	public:
		static constexpr size_t PageSize = 1024;

		const JitCacheEntry* find(const TWord _pc) const
		{
			const auto page = _pc / PageSize;
			if (page >= m_pages.size() || !m_pages[page])
				return nullptr;
			return &(*m_pages[page])[_pc % PageSize];
		}

		JitCacheEntry* find(const TWord _pc)
		{
			return const_cast<JitCacheEntry*>(static_cast<const JitCache&>(*this).find(_pc));
		}

		JitBlockRuntimeData* getBlock(const TWord _pc) const
		{
			const auto* entry = find(_pc);
			return entry ? entry->block : nullptr;
		}

		JitCacheEntry& getOrCreate(const TWord _pc)
		{
			const auto page = _pc / PageSize;
			if (page >= m_pages.size())
				m_pages.resize(page + 1);
			if (!m_pages[page])
				m_pages[page] = std::make_unique<Page>();
			return (*m_pages[page])[_pc % PageSize];
		}

		template<typename TFunc> void forEachPrivate(TFunc _func) const
		{
			for (size_t page = 0; page < m_pages.size(); ++page)
			{
				if (!m_pages[page])
					continue;
				for (size_t i = 0; i < PageSize; ++i)
					_func(page * PageSize + i);
			}
		}

	private:
		using Page = std::array<JitCacheEntry, PageSize>;
		std::vector<std::unique_ptr<Page>> m_pages;
	};
}

#include "jitblockchain.h"

#include "dsp.h"
#include "jitasmjithelpers.h"
#include "jitblockruntimedata.h"
#include "jitblock.h"
#include "jitemitter.h"
#include "jitprofilingsupport.h"
#include "asmjit/core/jitruntime.h"
#include "jitblockemitter.h"

namespace dsp56k
{
	void funcRun(JitDspPtr* _jit, TWord _pc) noexcept;
	void funcCreate(JitDspPtr* _jit, TWord _pc) noexcept;
	void funcRecreate(JitDspPtr* _jit, TWord _pc) noexcept;

	JitBlockChain::JitBlockChain(Jit& _jit, const JitDspMode& _mode, const size_t _usedFuncSize) : m_jit(_jit), m_mode(_mode)
	{
		m_logger.reset(new AsmJitLogger());
		m_errorHandler.reset(new AsmJitErrorHandler());

		if(_usedFuncSize)
			ensureFuncSize(_usedFuncSize);
	}

	JitBlockChain::~JitBlockChain()
	{
		for (const auto& page : m_jitCache.pages())
		{
			if(!page)
				continue;
			for (auto& entry : *page)
			{
				if(entry.block)
					destroy(entry.block);

				if(entry.singleOpCache)
				{
					for (const auto& it : *entry.singleOpCache)
						release(it.second);
					entry.singleOpCache->clear();
				}
			}
		}
	}

	bool JitBlockChain::canBeDefaultExecuted(const TWord _pc) const
	{
		const auto* block = getBlock(_pc);
		return block && (m_jitFuncs[_pc] == block->getFunc() || m_jitFuncs[_pc] == &funcRun);
	}

	void JitBlockChain::occupyArea(JitBlockRuntimeData* _block)
	{
		const auto first = _block->getPCFirst();
		const auto last = first + _block->getPMemSize();

		ensureFuncSize(last - 1);

		for (auto i = first; i < last; ++i)
		{
			auto& entry = m_jitCache.getOrCreate(i);
			assert(entry.block == nullptr || entry.block == _block);
			entry.block = _block;
			if (i == first)
				m_jitFuncs[i] = Jit::updateRunFunc(entry);
			else
				m_jitFuncs[i] = &funcRecreate;
		}

		m_jit.addLoop(_block->getInfo());
	}

	void JitBlockChain::unoccupyArea(const JitBlockRuntimeData* _block)
	{
		const auto first = _block->getPCFirst();
		const auto last = first + _block->getPMemSize();

		for(auto i=first; i<last; ++i)
		{
			m_jitCache.find(i)->block = nullptr;
			m_jitFuncs[i] = &funcCreate;
		}

		const auto& info = _block->getInfo();
		m_jit.removeLoop(info);
	}

	void JitBlockChain::create(const TWord _pc, bool _execute)
	{
//		LOG("Create @ " << HEX(_pc));// << std::endl << cacheEntry.block->getDisasm());

		auto* cacheEntry = m_jitCache.find(_pc);

		if(cacheEntry && cacheEntry->singleOpCache)
		{
			TWord opA;
			TWord opB;
			m_jit.dsp().memory().getOpcode(_pc, opA, opB);

			// try to find two-word op first
			auto key = JitBlockRuntimeData::getSingleOpCacheKey(opA, opB);

			auto it = cacheEntry->findSingleOp(key);

			uint32_t cacheEntryLen = 2;

			// if not found, try one-word op
			if(!cacheEntry->isValid(it))
			{
				key = JitBlockRuntimeData::getSingleOpCacheKey(opA, JitBlockRuntimeData::SingleOpCacheIgnoreWordB);
				it = cacheEntry->findSingleOp(key);
				cacheEntryLen = 1;
			}

			if(cacheEntry->isValid(it))
			{
				if(cacheEntryLen == 1 || !getBlock(_pc + 1))
				{
//					LOG("Returning single-op " << HEX(opA) << " at PC " << HEX(_pc));
					assert(cacheEntry->block == nullptr);

					cacheEntry->block = it->second;
					cacheEntry->removeSingleOp(it);

					occupyArea(cacheEntry->block);

					if(_execute)
						exec(_pc);
					return;
				}
			}
		}

		emit(_pc);
		if(_execute)
			exec(_pc);
	}

	void JitBlockChain::notifyPMemWrite(const TWord _addr, const bool _isCurrentChain)
	{
		destroy(_addr);
		if(_isCurrentChain)
			ensureFuncSize(_addr);
	}

	DspRegs& JitBlockChain::getDspRegs() const
	{
		return m_jit.dsp().regs();
	}

	void JitBlockChain::destroyParents(JitBlockRuntimeData* _block)
	{
		for (const auto parent : _block->getParents())
		{
			const auto* entry = m_jitCache.find(parent);
			if(!entry)
				continue;

			if (entry->block)
				destroy(entry->block);

			// single op cached entries that are calling the child block need to go, too. They have been created at a time when _block was not a volatile P block yet
			if(entry->singleOpCache)
			{
				for(auto it = entry->singleOpCache->begin(); it != entry->singleOpCache->end();)
				{
					auto* b = it->second;
					if (b->getChild() == _block->getPCFirst() || b->getNonBranchChild() == _block->getPCFirst())
					{
						release(b);
						entry->singleOpCache->erase(it++);
					}
					else
					{
						++it;
					}
				}
			}
		}
		_block->clearParents();
	}

	void JitBlockChain::destroy(JitBlockRuntimeData* _block)
	{
		destroyParents(_block);

		unoccupyArea(_block);

		if(m_jit.getConfig().cacheSingleOpBlocks && _block->getPMemSize() <= 2 && _block->getEncodedInstructionCount() == 1)
		{
			// if a single-word-op, cache it
			const auto first = _block->getPCFirst();
			auto& cacheEntry = *m_jitCache.find(first);
			const auto op = _block->getSingleOpCacheKey();

			if(!cacheEntry.containsSingleOp(op))
			{
//				LOG("Caching single-op block " << HEX(op) << " at PC " << HEX(first));

				cacheEntry.addSingleOp(op, _block);
				return;
			}
		}

//		LOG("Destroying JIT block at PC " << HEX(first) << ", length " << _block->getPMemSize() << ", asm = " << _block->getDisasm());

		release(_block);
	}

	void JitBlockChain::destroy(const TWord _pc)
	{
		const auto block = getBlock(_pc);
		if (block)
			destroy(block);
	}

	void JitBlockChain::destroyToRecreate(const TWord _pc)
	{
		const auto block = getBlock(_pc);

		if (block && block->getPCFirst() != _pc)
			destroy(block);
	}

	void JitBlockChain::release(JitBlockRuntimeData* _block)
	{
#if DSP56300_DEBUGGER
		auto* d = m_jit.dsp().getDebugger();
		if(d)
			d->onJitBlockDestroyed(m_mode, _block->getInfo().pc);
#endif
		assert(m_codeSize >= _block->codeSize());
		m_codeSize -= _block->codeSize();
		m_jit.getRuntime()->release(_block->getFunc());

		m_jit.releaseBlockRuntimeData(_block);

//		LOG("Total code size now " << (m_codeSize >> 10) << "kb");
	}

	void JitBlockChain::recreate(const TWord _pc)
	{
		// there is code, but the JIT block does not start at the PC position that we want to run. We need to throw the block away and regenerate
//		LOG("Unable to jump into the middle of a block, destroying existing block & recreating from " << HEX(pc));
		m_jit.destroyToRecreate(_pc);
		create(_pc, true);
	}

	JitBlockRuntimeData* JitBlockChain::getChildBlock(JitBlockRuntimeData* _parent, TWord _pc, bool _allowCreate/* = true*/)
	{
		if (!m_jit.getConfig().linkJitBlocks)
			return nullptr;

		if (_parent)
			occupyArea(_parent);

		if (m_jit.isVolatileP(_pc))
			return nullptr;

		if(auto* block = getBlock(_pc))
		{
			if(block->getPCFirst() == _pc)
			{
				// A null dispatch entry marks a circular reference to a block still being generated.
				return m_jitFuncs[_pc] && canBeDefaultExecuted(_pc) ? block : nullptr;
			}

			// A jump into an existing block requires regenerating it unless it belongs to this generation.
			if(!_allowCreate || isBeingGeneratedRecursive(block))
				return nullptr;
			destroy(block);
		}

		if(!_allowCreate)
			return nullptr;

		ensureFuncSize(_pc);
		create(_pc, false);

		if(!canBeDefaultExecuted(_pc))
			return nullptr;

		// Linking a block that covers volatile P would force its parents to be recreated on a write.
		auto* block = getBlock(_pc);
		for(TWord i = _pc; i < _pc + block->getPMemSize(); ++i)
		{
			if(m_jit.isVolatileP(i))
				return nullptr;
		}
		return block;
	}

	JitBlockRuntimeData* JitBlockChain::emit(TWord _pc)
	{
		auto* emitter = m_jit.acquireEmitter(_pc);

//		m_logger->addFlags(asmjit::FormatFlags::kHexImms | /*asmjit::FormatFlags::kHexOffsets |*/ asmjit::FormatFlags::kMachineCode);
//		emitter->codeHolder.setLogger(m_logger.get());

		if(m_jit.getConfig().asmjitDiagnostics)
		{
			emitter->emitter.addDiagnosticOptions(asmjit::DiagnosticOptions::kValidateIntermediate);
			emitter->emitter.addDiagnosticOptions(asmjit::DiagnosticOptions::kValidateAssembler);
		}

		emitter->codeHolder.setErrorHandler(m_errorHandler.get());
		emitter->codeHolder.init(m_jit.getRuntime()->environment());
		emitter->codeHolder.attach(&emitter->emitter);

		auto* b = m_jit.acquireBlockRuntimeData();

		m_errorHandler->setBlock(b);

		m_generatingBlocks.insert(std::make_pair(_pc, b));

		if(!emitter->block.emit(*b, this, _pc, m_jitCache, m_jit.getVolatileP(), m_jit.getLoops(), m_jit.getLoopEnds(), m_jit.getProfilingSupport()))
		{
			LOG("FATAL: code generation failed for PC " << HEX(_pc));
			m_jit.releaseBlockRuntimeData(b);
			m_generatingBlocks.erase(_pc);
			m_jit.releaseEmitter(emitter);
			return nullptr;
		}

		m_generatingBlocks.erase(_pc);

		emitter->emitter.finalize();

		TJitFunc func;

		const auto err = m_jit.getRuntime()->add(&func, &emitter->codeHolder);

		if(err)
		{
			const auto* const errString = asmjit::DebugUtils::errorAsString(err);
			LOG("JIT failed: " << err << " - " << errString << "PC " << HEX(_pc));
			m_jit.releaseEmitter(emitter);
			return nullptr;
		}

		b->finalize(func, emitter->codeHolder);
		m_codeSize += emitter->codeHolder.codeSize();

		m_jit.releaseEmitter(emitter);

//		LOG("Total code size now " << (m_codeSize >> 10) << "kb");

		occupyArea(b);

		auto* profiling = m_jit.getProfilingSupport();
		if (profiling)
			profiling->addJitBlock(*b);

#if DSP56300_DEBUGGER
		auto* d = m_jit.dsp().getDebugger();
		if(d)
			d->onJitBlockCreated(m_mode, b);
#endif
		return b;
	}

	bool JitBlockChain::isBeingGeneratedRecursive(const JitBlockRuntimeData* _block) const
	{
		if (!_block)
			return false;

		if (isBeingGenerated(_block))
			return true;

		for (const auto parent : _block->getParents())
		{
			if (isBeingGeneratedRecursive(getBlock(parent)))
				return true;
		}
		return false;
	}

	bool JitBlockChain::isBeingGenerated(const JitBlockRuntimeData* _block) const
	{
		if (_block == nullptr)
			return false;

		for (const auto& it : m_generatingBlocks)
		{
			if (it.second == _block)
				return true;
		}
		return false;
	}

	void JitBlockChain::ensureFuncSize(const size_t _address)
	{
		if(_address < m_jitFuncs.size())
			return;

		constexpr size_t blockSize = 0x10000;
		const auto neededSize = (_address / blockSize + 1) * blockSize;
		// The dispatcher uses a dense table. Reserve only the entries the next
		// address range needs, without geometric growth on repeated resizes.
		m_jitFuncs.reserve(neededSize);
		m_jitFuncs.resize(neededSize, &funcCreate);
		m_jit.onFuncsResized(*this);
	}
}

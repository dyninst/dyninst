/*
 * See the dyninst/COPYRIGHT file for copyright information.
 *
 * We provide the Paradyn Tools (below described as "Paradyn")
 * on an AS IS basis, and do not warrant its validity or performance.
 * We reserve the right to update, modify, or discontinue this
 * software at any time.  We shall have no obligation to supply such
 * updates or modifications or any other form of support to you.
 *
 * By your use of Paradyn, you understand and agree that we (or any
 * other person or entity with proprietary rights in Paradyn) are
 * under no obligation to provide either maintenance services,
 * update services, notices of latent defects, or correction of
 * defects for Paradyn.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */
#ifndef _PARSER_H_
#define _PARSER_H_

#include "ParseData.h"
#include "JumpTableBases.h"

#include <set>
#include <vector>
#include <queue>
#include <utility>

#include "dyntypes.h"
#include "IBSTree.h"

#include "LockFreeQueue.h"

#include "IA_IAPI.h"
#include "InstructionAdapter.h"

#include "CodeObject.h"
#include "CFG.h"
#include "ParseCallback.h"

#include "common/src/dthread.h"
#include <boost/thread/lockable_adapter.hpp>
#include <boost/thread/shared_mutex.hpp>
#include <unordered_map>

using namespace std;

typedef Dyninst::InsnAdapter::IA_IAPI InstructionAdapter_t;

namespace Dyninst {
    namespace ParseAPI {

        class CFGModifier;

/** This is the internal parser **/
        class Parser {
            // The CFG modifier needs to manipulate the lookup structures,
            // which are internal Parser data.
            friend class CFGModifier;

        private:

            // Owning code object
            CodeObject &_obj;

            // CFG object factory
            CFGFactory &_cfgfact;

            // Callback notifications
            ParseCallbackManager &_pcb;

            // region data store
            ParseData *_parse_data;

            // where a jump table read without a bound ends
            JumpTableBases _table_bases;

            // All allocated frames
            LockFreeQueue<ParseFrame *> frames;

            boost::atomic<bool> delayed_frames_changed;

            // Orders functions that share an address.  Addresses are unique only within a
            // region: in a relocatable object the regions overlap, and functions in different
            // regions can share an address.  The key is the file offset of the region read
            // through SymtabAPI, which differs for every section that holds code and does not
            // change after the file is loaded; it is 0 for any other code source.
            // Region::getDiskOffset would not do: for ELF it is the section address, 0 for
            // every section of a relocatable object.  Nor would the section number:
            // Symtab::addRegion renumbers the regions after the one it inserts.
            static Address region_order(const CodeRegion* r);

            // Frames waiting for a callee's return status, keyed by the callee.  Waiters
            // are resumed in the order of the set, and the delayed callees are visited in
            // the order of delayed_funcs_by_addr(); both orders are by function address,
            // then region_order, which keeps the serial parse order, and with it the jump
            // table results, independent of the order in which parse frames are created.
            struct FrameByAddr {
                bool operator()(const ParseFrame* a, const ParseFrame* b) const {
                    if (a->func->addr() != b->func->addr())
                        return a->func->addr() < b->func->addr();
                    const Address ra{region_order(a->func->region())};
                    const Address rb{region_order(b->func->region())};
                    if (ra != rb)
                        return ra < rb;
                    return a < b;
                }
            };
            using DelayedFrames = std::set<ParseFrame*, FrameByAddr>;
            dyn_c_hash_map<Function*, DelayedFrames> delayed_frames;
            // Iterating a dyn_c_hash_map is undefined while any other thread calls a member
            // of it.  delayed_frames is only modified concurrently by the tasks of the
            // parallel region in ProcessFrames, so call this only outside that region (it
            // asserts that no OpenMP parallel region is active).
            std::vector<Function*> delayed_funcs_by_addr() const;

            // differentiate those provided via hints and
            // those found through RT or speculative parsing
            dyn_c_vector<Function *> hint_funcs;
            dyn_c_vector<Function *> discover_funcs;

            set<Function *, Function::less> sorted_funcs;
            set<Function*> deleted_func;

            // PLT, IAT entries
            dyn_hash_map<Address, string> plt_entries;
            dyn_hash_map<Address, std::pair<string, Address>> reladyn_entries;
            dyn_hash_map<Address, string> symtab_entries;

    // a sink block for unbound edges
    boost::atomic<Block *> _sink;
#ifdef ADD_PARSE_FRAME_TIMERS
    dyn_c_hash_map<unsigned int, unsigned int > time_histogram;
#endif
    enum ParseState {
        UNPARSED,       // raw state
        PARTIAL,        // parsing has started
        COMPLETE,       // full parsing -- range queries are invalid
        RETURN_SET,
        FINALIZED,
        UNPARSEABLE     // error condition
    };
    ParseState _parse_state;

    // Whether finalize(Function*) links a function's return blocks to its
    // callers. Parser::finalize() turns it off for its first pass over the
    // functions.
    bool _link_returns{true};
        public:
            Parser(CodeObject &obj, CFGFactory &fact, ParseCallbackManager &pcb);

            ~Parser();

            /** Initialization & hints **/
            void add_hint(Function *f);

            // functions
            Function *findFuncByEntry(CodeRegion *cr, Address entry);

            int findFuncsByBlock(CodeRegion *cr, Block *b, set<Function*> &funcs);

            int findFuncs(CodeRegion *cr, Address addr, set<Function *> &funcs);

            int findFuncs(CodeRegion *cr, Address start, Address end, set<Function *> &funcs);

            // blocks
            Block *findBlockByEntry(CodeRegion *cr, Address entry);

            int findBlocks(CodeRegion *cr, Address addr, set<Block *> &blocks);

            // returns current blocks without parsing.
            int findCurrentBlocks(CodeRegion *cr, Address addr, std::set<Block *> &blocks);

            int findCurrentFuncs(CodeRegion *cr, Address addr, set<Function *> &funcs);

            Block *findNextBlock(CodeRegion *cr, Address addr);

            void parse();

            void parse_at(CodeRegion *cr, Address addr, bool recursive, FuncSource src);

            void parse_at(Address addr, bool recursive, FuncSource src);

            void parse_at(const std::vector<Address> &addrs, bool recursive, FuncSource src);

            void parse_at(const std::vector<std::pair<Address, CodeRegion *>> &addrs, bool recursive, FuncSource src);

            void parse_edges(vector<ParseWorkElem *> &work_elems);

            CFGFactory &factory() const { return _cfgfact; }

            CodeObject &obj() { return _obj; }
            JumpTableBases const &tableBases() const { return _table_bases; }

            // removal
            void remove_block(Block *);

            void remove_func(Function *);

            void move_func(Function *, Address new_entry, CodeRegion *new_reg);

        public:
            /** XXX all strictly internals below this point **/
            Block* record_block(Block *b);

            void record_func(Function *f);

            void init_frame(ParseFrame &frame);

            bool finalize(Function *f);

        private:
            void parse_vanilla();
            void cleanup_frames();
            void parse_gap_heuristic(CodeRegion *cr);

            bool getGapRange(CodeRegion*, Address, Address&, Address&,
                             const std::set<std::pair<Address, Address> >& known_extents);
            void probabilistic_gap_parsing(CodeRegion *cr);

            ParseFrame::Status frame_status(CodeRegion *cr, Address addr);

            /** CFG structure manipulations **/
            void end_block(Block *b, InstructionAdapter_t *ah);

            Block *block_at(ParseFrame &frame,
                            Function *owner,
                            Address addr,
                            Block *&split);

            pair<Block *, Edge *> add_edge(
                    ParseFrame &frame,
                    Function *owner,
                    Block *src,
                    Address src_addr,
                    Address dst,
                    EdgeTypeEnum et,
                    Edge *exist);

            Block *follow_fallthrough(Block *b, Address addr);

            Edge *link_addr(Address src, Block *dst, EdgeTypeEnum et, bool sink, Function* func);
            Edge *link_block(Block* src, Block *dst, EdgeTypeEnum et, bool sink);


            Edge *link_tempsink(Block *src, EdgeTypeEnum et);

            void relink(Edge *exist, Block *src, Block *dst);

            pair<Function *, Edge *> bind_call(
                    ParseFrame &frame, Address target, Block *cur, Edge *exist);

    void parse_frames(LockFreeQueue<ParseFrame *> &, bool);
    void parse_frame(ParseFrame & frame,bool);
    bool parse_frame_one_iteration(ParseFrame & frame, bool);
    bool inspect_value_driven_jump_tables(ParseFrame &);

    void resumeFrames(Function * func, LockFreeQueue<ParseFrame *> & work);

    // defensive parsing details
    void tamper_post_processing(LockFreeQueue<ParseFrame *>&, ParseFrame *);
    ParseFrame * getTamperAbsFrame(Function *tamperFunc);

            /* implementation of the parsing loop */
            void ProcessUnresBranchEdge(
                    ParseFrame &,
                    Block *,
                    InstructionAdapter_t *,
                    Address target);

            void ProcessCallInsn(
                    ParseFrame &,
                    Block *,
                    InstructionAdapter_t *,
                    bool,
                    bool,
                    bool,
                    Address);

            void ProcessSyscallInsn(
                    ParseFrame &,
                    Block *,
                    InstructionAdapter_t *);

            void ProcessReturnInsn(
                    ParseFrame &,
                    Block *,
                    InstructionAdapter_t *);

            bool ProcessCFInsn(
                    ParseFrame &,
                    Block *,
                    InstructionAdapter_t *);

            void finalize();

            void finalize_funcs(dyn_c_vector<Function *> &funcs);
	    void clean_bogus_funcs(dyn_c_vector<Function*> &funcs);
            void finalize_ranges();
            void finalize_jump_tables();
            void delete_bogus_edges(Edge*);
            bool set_edge_parsing_status(ParseFrame&, Address addr, Block *b);
            void update_function_ret_status(ParseFrame &, Function*, ParseWorkElem* );
            void record_hint_functions();



            void invalidateContainingFuncs(Function *, Block *);

            bool getSyscallNumber(Function *, Block *, Address, Architecture, long int &);

            friend class CodeObject;

    Mutex<true> parse_mutex;

    struct NewFrames : public std::set<ParseFrame*>, public boost::lockable_adapter<boost::mutex> {};

    LockFreeQueueItem<ParseFrame *> *ProcessOneFrame(ParseFrame *pf, bool recursive);

    void SpawnProcessFrame(ParseFrame *frame, bool recursive);

    void ProcessFrames(LockFreeQueue<ParseFrame *> *work_queue, bool recursive);

    void LaunchWork(LockFreeQueueItem<ParseFrame*> *frame_list, bool recursive);


    void processCycle(LockFreeQueue<ParseFrame *> &work, bool recursive);

    void processFixedPoint(LockFreeQueue<ParseFrame *> &work, bool recursive);

    LockFreeQueueItem<ParseFrame *> *postProcessFrame(ParseFrame *pf, bool recursive);

            void updateBlockEnd(Block *b, Address addr, Address previnsn, region_data *rd) const;

            // Range data is initialized through writing to interval trees.
            // This is intrinsitcally mutual exclusive. So we delay this initialization until
            // someone actually needs this.
            //
            // Note: this has to be run in a single thread.
            vector<Function*> funcs_to_ranges;            

            dyn_c_hash_map<Block*, std::set<Function* > > funcsByBlockMap;
        };

    }
}


#endif

/**
 * Furnace Tracker - multi-system chiptune tracker
 * Copyright (C) 2021-2022 tildearrow and contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#ifndef _TIAZIP_EXPORT_H
#define _TIAZIP_EXPORT_H

#include "../engine.h"
#include "registerDump.h"
#include "suffixTree.h"
#include "huffman.h"
#include <set>

const size_t NUM_ZIP_CHANNELS = 2;

enum JUMP_POINTER_TYPE {
  LONG,
  SHORT,
  INDEX
};

// decode-time model: what the player does to decode one code, counted by validateBitstreams.
// calibrate.sh (tiazip experiments) fits a cycle cost to each by least squares from Stella runs.
enum DECODE_OP {
  OP_HSYM,      // Huffman symbols read (jsr audio_stream_read_symbol)
  OP_HBIT,      // bits read inside Huffman symbols
  OP_HLOAD,     // stream bytes loaded inside Huffman symbols
  OP_FBIT,      // fixed-width bits read (read_symbol_y: jump pointers, literal frequencies)
  OP_FLOAD,     // stream bytes loaded inside fixed-width reads
  OP_W111, OP_W110, OP_W101, OP_W100, OP_W011, OP_W010, OP_W001,
  OP_BACK,
  OP_SUSTAIN,
  OP_BRANCH,    // BRANCH_POINT command
  OP_DJUMP,     // TAKE_DATA_JUMP command in the data stream
  OP_STOP,      // end of song: restart and decode the first frame again
  OP_SPAN_SKIP, OP_SPAN_DJUMP, OP_SPAN_TJUMP, OP_SPAN_RLAST, OP_SPAN_RFF,
  OP_TAKE_LONG, OP_TAKE_SHORT, OP_TAKE_INDEX, // jump pointers taken
  OP_SKIP_LONG, OP_SKIP_SHORT, OP_SKIP_INDEX, // jump pointers skipped (SKIP, and after every return)
  OP_SHIFT,     // shift loop turns after a jump (bit offset of the target)
  OP_SAVE,      // return points saved
  OP_FFUP,      // furthest return point moved
  OP_FREQLIT,   // literal (5-bit) frequency
  OP_HCYC,      // cycles of the Huffman decoder loop, worked out exactly from the code tables (no byte loads)
  OP_NOTESAVE,  // back player: a write of control or frequency first copies the note to the previous one
  NUM_DECODE_OPS
};

struct DecodeOps {
  int n[NUM_DECODE_OPS];
  DecodeOps() { for (int i = 0; i < NUM_DECODE_OPS; i++) n[i] = 0; }
  void add(const DecodeOps &o) { for (int i = 0; i < NUM_DECODE_OPS; i++) n[i] += o.n[i]; }
  void sub(const DecodeOps &o) { for (int i = 0; i < NUM_DECODE_OPS; i++) n[i] -= o.n[i]; }
};

class DivExportTIAZip : public DivROMExport {

  DivEngine* e;
  std::thread* exportThread = NULL;
  DivROMExportProgress progress[2];
  bool running, failed, mustAbort;

  int jumpMapBits;
  int compressionLevel;
  int minSpanLength;
  int maxSustain;
  bool returnFF;
  bool branchPointerOptimization;
  bool backCommand;
  std::vector<std::vector<unsigned short>> codeNotes; // note (cx << 8 | fx) after each code, for validation
  size_t baseDataOffset;
  size_t blockSize;
  int addressBits;
  int addressIndexBits;
  bool changeControlPredict;
  bool changeFrequencyPredict;
  size_t branchWeight;

  // decode-time model and limit (cycleWeights, cycleLimit)
  std::map<String, double> cycleWeights;
  bool cycleLimit;
  bool writeDecodeOps;
  std::vector<std::vector<DecodeOps>> codeBoundaryOps; // per stream, per code: ops from the code before to this command
  std::vector<std::vector<DecodeOps>> codeOwnOps;      // per stream, per code: ops of the code itself
  std::vector<std::vector<size_t>> copyMaps;           // per stream: leftmost copy of every code
  std::vector<std::set<size_t>> protectedCodes;        // per stream: leftmost codes that must be followed by the next code
  double opCycles(const DecodeOps &ops) const;
  bool readCycleWeights(const String &path);
  size_t applyCycleLimit(String &report);
  void writeDecodeOpsFile();
  void resetEncoding();
  std::map<const HuffmanTree *, std::map<AlphaCode, int>> huffmanCycles; // per tree and symbol: OP_HCYC
  size_t computeHuffmanCycles();

  // search (plan 3 of the tiazip experiments): search=true, default off. Each part can be turned off alone.
  bool search;
  bool searchPrior;     // finding 2: longest earlier match, clipped and overlapping
  bool searchLabel;     // a stored code falls through to the next stored code, not only to the next position
  bool searchGroups;    // finding 5: pitch tables grouped by exact size over every grouping
  bool searchJumpTypes; // finding 6: jump-type codes from real counts
  bool searchSustain;   // finding 7: hold length chosen by size, up to 127
  bool searchJumpMap;   // finding 9: jump table entries only where they save bits; index bits chosen by size
  bool searchAnneal;    // finding 1: simulated annealing over which positions share a stored code
  bool searchSemantic;  // finding 3: a stored code may stand in for any code that leaves the same registers
  int searchSemanticFrom; // finding 3 from this annealing round on
  bool searchSkip;      // finding 10: a branch point's pointer goes where returns do not already reach
  bool searchSlides;    // finding 11: volume slides only for runs long enough, chosen by size
  int slideMinSteps;    // a volume slide needs this many steps (1: every run)
  int searchMoves;      // annealing moves, in thousands, per round
  int searchRounds;     // annealing rounds
  int searchSeed;
  bool overlapMatches;  // the greedy takes overlapping matches (finding 2)
  bool assembleFixed;   // assembleSearch keeps the choices it made last time
  double searchTemp;    // starting temperature, in bits
  double searchTempEnd; // final temperature, in bits
  double searchLatePenalty; // bits: what the annealing counts for a frame its model makes late
  int jumpMinUses;      // a jump target needs this many uses for a table entry (default 2)
  std::map<AlphaCode, size_t> lastJumpTypeCounts; // jump pointers of each type in the last assembly
  std::map<AlphaCode, size_t> jumpTypeWeights; // finding 6: the jump-type code weights (empty: the default)
  std::vector<std::vector<AlphaCode>> playedSequences; // per stream: the code played at each position (finding 3)
  std::vector<std::set<size_t>> sealedPositions;      // per stream: stored codes that must be followed by the next, wherever they play
  std::vector<std::set<size_t>> isolatedPositions;    // per stream: positions stored alone, followed by the next position stored
  void buildCodeSequences(
    std::vector<AlphaCode> &alphabet,
    std::map<AlphaCode, AlphaChar> &index,
    std::map<AlphaChar, size_t> &alphaCharWeights
  );
  void encodeGreedyRounds(
    const std::vector<AlphaCode> &alphabet,
    const std::map<AlphaCode, AlphaChar> &index,
    const std::map<AlphaChar, size_t> &alphaCharWeights
  );
  void greedyCopyMap(
    size_t subsong,
    int channel,
    const std::vector<AlphaCode> &codeSequence,
    const std::set<size_t> &protect,
    std::vector<size_t> &copyMap
  );
  void labelCopyMap(
    size_t subsong,
    int channel,
    const std::vector<AlphaCode> &codeSequence,
    const std::vector<size_t> &copyMap,
    std::vector<AlphaCode> &compressedCodeSequence,
    std::vector<AlphaCode> &trackSequence,
    std::map<size_t, size_t> &trackPositionMap
  );
  void rewriteReturns(
    std::vector<AlphaCode> &compressedCodeSequence,
    std::vector<AlphaCode> &trackSequence,
    std::map<size_t, size_t> &trackPositionMap
  );
  size_t encodeFromCopyMaps(bool withCycles);
  size_t searchGreedy(
    const std::vector<AlphaCode> &alphabet,
    const std::map<AlphaCode, AlphaChar> &index,
    const std::map<AlphaChar, size_t> &alphaCharWeights
  );
  std::vector<std::vector<std::pair<unsigned short, unsigned short>>> priorMatches; // per stream: (start, length) of the longest earlier match
  std::set<std::pair<int, int>> groupTogether; // finding 3: waveforms whose pitch tables must be the same

  size_t assembleSearch();
  size_t totalBytes();
  size_t searchCycleLimit(String &report, size_t &over);
  void searchEncode();
  void annealCopyMaps();
  void checkPlayedRegisters();
  void computeMergedFrequenciesSearch();

  // assembly area 

  std::vector<RegisterDump*> registerDumps;
  std::vector<std::vector<AlphaCode>> codeSequences;
  std::vector<std::vector<AlphaCode>> compressedCodeSequences;
  std::vector<std::vector<AlphaCode>> trackSequences;
  std::vector<std::map<size_t, size_t>> trackPositionMaps; // for each track jump, starting data stream position
  std::vector<Bitstream *> dataStreams;
  std::vector<Bitstream *> trackStreams;

  // huffman code generation

  std::map<AlphaCode, size_t> dataCommandFrequencyMap;
  std::vector<CodebookEntry> dataCommandCodebook;
  HuffmanTree *dataCommandCodeTree = NULL;
  std::map<AlphaCode, std::vector<bool>> dataCommandCodes;

  std::map<AlphaCode, size_t> trackCommandFrequencyMap;
  std::vector<CodebookEntry> trackCommandCodebook;
  HuffmanTree *trackCommandTree = NULL;
  std::map<AlphaCode, std::vector<bool>> trackCommandCodes;

  std::map<AlphaCode, size_t> controlFrequencyMap;
  std::vector<CodebookEntry> controlCodebook;
  HuffmanTree *controlTree = NULL;
  std::map<AlphaCode, std::vector<bool>> controlCodes;
  
  std::map<AlphaCode, size_t> volumeFrequencyMap;
  std::vector<CodebookEntry> volumeCodebook;
  HuffmanTree *volumeTree = NULL;
  std::map<AlphaCode, std::vector<bool>> volumeCodes;

  std::map<AlphaCode, size_t> durationFrequencyMap;
  std::vector<CodebookEntry> durationCodebook;
  HuffmanTree *durationTree = NULL;
  std::map<AlphaCode, std::vector<bool>> durationCodes;

  std::map<AlphaCode, size_t> velocityFrequencyMap;
  std::vector<CodebookEntry> velocityCodebook;
  HuffmanTree *velocityTree = NULL;
  std::map<AlphaCode, std::vector<bool>> velocityCodes;

  std::map<AlphaCode, size_t> jumpTypeFrequencyMap;
  std::vector<CodebookEntry> jumpTypeCodebook;
  HuffmanTree *jumpTypeCodeTree = NULL;
  std::map<AlphaCode, std::vector<bool>> jumpTypeCodes;

  std::map<AlphaCode, std::map<AlphaCode, size_t>> initialControlMap;
  std::map<AlphaCode, std::map<AlphaCode, size_t>> initialFrequencyMap;
  std::map<AlphaCode, AlphaCode> controlCodeMergeMap;
  std::map<AlphaCode, std::map<AlphaCode, size_t>> mergedFrequencyMap;
  std::map<AlphaCode, std::vector<CodebookEntry>> mergedFrequencyCodebooks;
  std::map<AlphaCode, HuffmanTree *> mergedFrequencyTrees;
  std::map<AlphaCode, std::map<AlphaCode, std::vector<bool>>> mergedFrequencyCodes;
  std::map<AlphaCode, std::map<AlphaCode, size_t>> mergedControlMap;
  std::map<AlphaCode, std::vector<CodebookEntry>> mergedControlCodebooks;
  std::map<AlphaCode, HuffmanTree *> mergedControlTrees;
  std::map<AlphaCode, std::map<AlphaCode, std::vector<bool>>> mergedControlCodes;

  // jump statistics
  std::map<AlphaCode, size_t> jumpFrequencyMap;
  std::map<AlphaCode, size_t> gotoFrequencyMap; 
  std::vector<size_t> jumpTableAddresses;

  //
  // LZ-type encoding 
  // compressed sequences
  //
  void writeTrackDataTIAZip(int compressionLevel, int minSpanLength, int maxSustain, int jumpMapBits);
  
  size_t encodeChannelStateCodes(
    const ChannelState& next,
    const char duration,
    const ChannelState& last,
    const int velocity,
    std::vector<AlphaCode> &out,
    bool canBack = false,
    unsigned char prevCx = 0,
    unsigned char prevFx = 0
  );

  void compressCodeSequence(
    size_t subsong,
    int channel,
    const std::vector<AlphaCode> &alphabet,
    const std::map<AlphaCode, AlphaChar> &index,
    const std::map<AlphaChar, size_t> &alphaCharWeights,
    size_t branchWeight,
    const std::vector<AlphaCode>&codeSequence,
    std::vector<AlphaCode> &compressedCodeSequence,
    std::vector<AlphaCode> &trackSequence,
    std::map<size_t, size_t> &trackPositionMap,
    const std::set<size_t> &protect,
    std::vector<size_t> &copyMapOut
  );

  void validateCodeSequence(
    size_t subsong,
    int channel,
    const std::vector<AlphaCode> &codeSequence,
    const std::vector<AlphaCode> &compressedCodeSequence,
    const std::vector<AlphaCode> &trackSequence
  );

  void computeMergedFrequenciesDefault();
  void computeMergedFrequenciesDynamic();
  void assembleBitstreams();

  Bitstream * assembleDatastream(
    const std::vector<AlphaCode> &compressedCodeSequence,
    const std::vector<JUMP_POINTER_TYPE> &jumpTypeAssignments,
    const std::map<AlphaCode, size_t> &jumpMap,
    const int channel,
    const size_t streamDataOffset,
    std::vector<size_t> &positionMap,
    std::vector<size_t> &tooBigJumps
  );

  void validateBitstreams();

  void writeBitstreams();
  size_t writeCodebookTables(SafeWriter *w, bool counting);

  void writeWaveformHeader(SafeWriter* w, const char* key);

  size_t writeCodebookLengths(
    SafeWriter* w,
    const char *label,
    const std::vector<CodebookEntry> &codebook,
    size_t &total
  );

  size_t writeCodebookFirstValues(
    SafeWriter* w,
    const char *label,
    const std::vector<CodebookEntry> &codebook,
    const std::map<AlphaCode, std::vector<bool>> &codeIndex
  );

  size_t writeCodebookLastValues(
    SafeWriter* w,
    const char *label,
    const std::vector<CodebookEntry> &codebook,
    const std::map<AlphaCode, std::vector<bool>> &codeIndex
  );

  size_t writeCommandCodes(
    SafeWriter* w,
    const char *label,
    const std::vector<CodebookEntry> &codebook,
    const std::map<AlphaCode, std::vector<bool>> &codeIndex
  );

  size_t writeJumpCodes(
    SafeWriter* w,
    const char *label,
    const std::vector<CodebookEntry> &codebook,
    const std::map<AlphaCode, std::vector<bool>> &codeIndex
  );

  size_t writeDataCodes(
    SafeWriter* w,
    const char *label,
    const std::vector<CodebookEntry> &codebook,
    const std::map<AlphaCode, std::vector<bool>> &codeIndex
  );

  void writeCodebookMacro(
    SafeWriter* w,
    const char *label,
    const char *track,
    const std::vector<CodebookEntry> &codebook
  );

  void run();

public:

  ~DivExportTIAZip();

  bool go(DivEngine* eng) override;
  bool isRunning() override;
  bool hasFailed() override;
  void abort() override;
  void wait() override;
  DivROMExportProgress getProgress(int index=0) override;

};

#endif // _TIAZIP_EXPORT_H
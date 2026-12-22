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

#include "tiaZip.h"
#include "suffixTree.h"
#include "huffman.h"

#include <fmt/printf.h>
#include <queue>
#include <set>
#include "../../ta-log.h"
#include <chrono>
#include <cstring>
#include <functional>
#include <random>
#include <cmath>
#include <algorithm>

// the search encodes many times: its trials leave the debug log out
static bool tiaZipQuiet = false;
#define logD(...) (tiaZipQuiet ? 0 : ::logD(__VA_ARGS__))

//
//  - high level goals
//    - create tools for exporting from furnace to multiple compact formats
//        - simple schemes with no bank switching
//        - more complex schemes with bank switching and/or dynamic decompression
//        - extremely low memory requirements
// - approach:
//    - current solution is an all in one furnace plugin that produces compressed output in a custom format, along with a player in 6502 assembly that can be compiled into a ROM or included in an existing ROM
//    - maybe better: an exporter that produces a highly annotated register dump, then separate tools for compression and packaging
//    - this would allow more flexibility in compression approaches and better testability
//    - for now will stick with all in one solution, but will try to keep it modular and testable
//  - compression goals
//    - Coconut_Mall in 4k
//       - JUMP+SKIP encoded  4350 data / 1213 jump = 5563
//       - JUMP+SKIP+POP+HUFF 3295 data / 536 jump = 3831   
//       - w/no multi cmd 3193 data / 629 jump = 3822
//       - w encoding bytes 3532 data / 629 jump = 4161
//       - w encoding bytes + less bits for volume 3296 data / 675 jump = 3971
//       - w more complex instruction set + RETURN  = 2936 data / 661 jump = 3596
//       - w validated output = 2998 data / 771 jump = 3769
//
// DONE
//  - alpha
//  - output schemes
//    - delta player
//    - simple player
//    - simple player with duration
//  - testability
//    - assemble test songs
//      - karri songs
//      - short 
//    - automate process and build
//      - all songs X all compressions
//    - automate headless stella run + capture reg writes
//    - automate headless stella run log comparison
//    - fix multi-song test
//  - glitches
//    - TIA_Spanish_Fly is slow again
//  - debugging
//    - debug output for byte codes
//  - suffix encoding tools
//    - multi-byte alpha encode scheme
//  - compression testing
//    - encode then decode at AlphaCode
//  - the good compression
//    - figure out compression scheme name
//    - produce actual bytecode output (can be messy)
//    - successful decoder in assembly
//    - encoding schemes
//        - JUMP (on 0, check jump stream)
//        - GOTO (on 0, check jump stream, on 0xf8 go straight to next)
//        - FORK (on 0x??, read bit off jump stream)
//        - POP back to last/front scheme (on 0x??, read from stack )
//        - try separating sustain/pause commands in data stream (hardcoded option)
//        - trial huffman code data stream
//          - construct huffman tree
//          - perform encoding of tree and stream
//          - try compressing jumps as well
//          - try encoding the bytes 
//          - try lossy compression :(
//          - try changing instruction set
//              - POP       0
//              - GOTO      1000-1FFF
//              - VOLUME    0-15
//              - FREQUENCY 0-31
//              - CONTROL   0-15
//              - DURATION  0-15
//              - variable length for sustain bits
//              - "next" volume +/- (bigrams?)
//          - create test decoder
//  - compression goals
//    - Coconut... small in 4k
//    - breakbeat in 4k
//    - test compression in 4k
//  - final output schemes
//    - compact no bank switching
//        - encoder
//        - decoder
//        - assembly
//        - warning if too big
//        - tested
//    - dynamic with zip
//        - trial span encoder - 3882 estimated bytes
//        - encoder
//        - decoder
//        - validated
//    - 2600 batari basic
//        - decoder
//    - compact with bank switching
//        - encoder
//        - decoder
//        - validated
//        - assembly
//        - tested
//    - zip with huffman and bank switching
//        - assembly
//        - tested: simple repeat
// BETA 
//  - final output schemes
//    - 7800 basic
//        - decoder
//    - 7800 zip
//        - decoder
//    - zip with huffman and bank switching
//        - tested: complex example
//    - zip with 4 channel isolation, huffman and bank switching
//        - tested: complex example
//  - compression goals
// >>> 18 + 18 + 6 + 6 + 8 + 8 + 12 + 12 + 17 + 17 + 23 + 23 + 20 + 20 + 22 + 22 + 7 + 7 + 18 + 18 + 2 + 2 + 16 + 16 + 14 + 14
// 366
// >>> 3577 + 366 current
// 3943
// >>> 18 + 12 + 16 + 31 + 31 + 16 + 16 + 14 + 1
// 155
// >>> 3741 + 155 base
// 3896
//    - Coconut Mall 4k
//        - try separate channel code compression (INCONCLUSIVE)
//        - try separate effects tracks (NO)
//        - try separate instrument encodings  (YES)
//        - instrumate ADSR to handle volume? (YES)
//        - properly analytic span compression analysis? (FAKED IT)
//        - try to optimize frequency tables
//          - consider if no table makes sense for some 
//          - exhaustive clustering combinations?
//        - try to optimize jump encoding
//          - can any gotos be eliminated?
//          - are there branch points where the skip is more / less likely
//        - try to optimize volume
//        - consider more adaptive coding
//        - consider arithmetic encoding somehow?
//    - compression nits
//        - double jumps exist
//        - 0 distance jumps could be skip except for return
//  - debugging
//    - proper analytic debug output for TIAZIP spans
//  - glitch
//    - two track jumps in one frame goes over
//      - try saving returns at start of branch then doing skips on return...?
//    - tia_entertainer has inconsistent timing, missing patterns
//      - missing pattern 0 causes glitching with FSEQ codex
//  - testability
//    - all targets test
//    - clean up test output
//  - dev help
//    - docs on how to use multiple schemes
//    - makefile aware of song size / compression
//  - code
//    - cleanup pass
//    - create binary builder
//  - usability
//    - documentation
//      - BASIC scheme
//      - TIAZIP scheme
//    - select target formats (asm, basic, rom)
//    - EZ mode - either select appropriate player (mini, etc) / or do bank switching by default
// STRETCH
//  - standalone tiazip tool
//  - moar output schemes
//    - Atari 8-bit exports
//    - DPC+ export
//  - zip compression
//    - use estimate of compression savings to guide span choice
//        - trial instrument / waveform scheme
//          - use slocum tuning?
//        - just use actual zip or 7z with augments?
//          - need low memory 6502 decoder
// 

bool DivExportTIAZip::go(DivEngine* eng) {
  progress[0].name = "Export";
  progress[0].amount = 0.0f;

  e = eng;
  running = true;
  failed = false;
  mustAbort = false;
  exportThread = new std::thread(&DivExportTIAZip::run, this);
  return true;
}

DivExportTIAZip::~DivExportTIAZip() {
  // BUGBUG: NEED?
  // delete exportThread;

  for (auto registerDump : registerDumps) {
    delete registerDump;
  }

  delete dataCommandCodeTree;
  delete trackCommandTree;
  delete controlTree;
  for (auto &x: mergedFrequencyTrees) {
    delete x.second;
  }
  for (auto &x: mergedControlTrees) {
    delete x.second;
  }
  delete volumeTree;
  delete durationTree;
  if (NULL != velocityTree) {
    velocityTree;
  }

}

void DivExportTIAZip::wait() {
  if (exportThread!=NULL) {
    exportThread->join();
    delete exportThread;
  }
}

void DivExportTIAZip::abort() {
  mustAbort=true;
  wait();
}

bool DivExportTIAZip::isRunning() {
  return running;
}

bool DivExportTIAZip::hasFailed() {
  return failed;
}

DivROMExportProgress DivExportTIAZip::getProgress(int index) {
  return progress[0];
}

void DivExportTIAZip::run() {

  bool debugRegisterDump = conf.getBool("debug", false);
  compressionLevel = conf.getInt("compressionLevel", 1);
  minSpanLength = conf.getInt("minSpanLength", 3);
  maxSustain = conf.getInt("maxSustain", 16);
  jumpMapBits = conf.getInt("jumpMapBits", 5);
  if (jumpMapBits < 1 || jumpMapBits > 8) {
    // the player reads an index into Y (at most 8 bits), and an index of 0 bits is no index
    logW("tiazip: jumpMapBits %d out of range 1 to 8, using %d", jumpMapBits, jumpMapBits < 1 ? 1 : 8);
    jumpMapBits = jumpMapBits < 1 ? 1 : 8;
  }
  returnFF = conf.getBool("returnFF", true);
  changeControlPredict = conf.getBool("changeControlPredict", true);
  changeFrequencyPredict = conf.getBool("changeFrequencyPredict", false);
  branchPointerOptimization = conf.getBool("bpo", false);
  branchWeight = conf.getInt("branchWeight", 13);
  // back: add the BACK command (return to the note before the current one, then read a volume).
  // needs the branch pointer player (bpo), whose copy tiazip_2b_player_core.asm decodes it.
  backCommand = conf.getBool("back", false) && branchPointerOptimization;

  // dataOrigin: the address of the first data stream byte (AUDIO_DATA_OFFSET) in the player ROM.
  // MiniPlayer.asm puts it at $F100; a layout that packs the core first must pass its real address.
  baseDataOffset = conf.getInt("dataOrigin", 0xF100);
  blockSize = (0x10000 - baseDataOffset) * 8;
  addressBits = 15;
  addressIndexBits = jumpMapBits;

  logD("maxSustain %d jumpMapBits %d", maxSustain, jumpMapBits);

  // decode time: cycleWeights=<file> gives the cycle cost of every decode operation (from calibrate.sh) and the
  // frame budget. With it, Track_cycles.txt lists the modelled decode cycles of every frame. cycleLimit=true (needs
  // the weights; default off) keeps every frame, the loop frame too, under the budget. decodeOps=true writes
  // Track_ops.txt, the operations counted in every frame, for calibration.
  cycleLimit = conf.getBool("cycleLimit", false);
  writeDecodeOps = conf.getBool("decodeOps", false);
  String cycleWeightsPath = conf.getString("cycleWeights", "");
  if (!cycleWeightsPath.empty() && !readCycleWeights(cycleWeightsPath)) {
    logE("tiazip: cannot read cycleWeights %s", cycleWeightsPath);
    failed = true;
    running = false;
    return;
  }
  if (cycleLimit && cycleWeights.empty()) {
    logE("tiazip: cycleLimit needs cycleWeights");
    failed = true;
    running = false;
    return;
  }
  if (conf.getInt("cycleBudget", 0) > 0) {
    cycleWeights["budget"] = conf.getInt("cycleBudget", 0);
  }

  // search=true (default off): plan 3's search. Each part is on with it, and can be turned off alone for a
  // measurement. searchMoves (thousands of annealing moves a round), searchRounds and searchSeed set its time; the
  // result depends only on the settings, not on the time it takes.
  search = conf.getBool("search", false);
  searchPrior = search && conf.getBool("searchPrior", true);
  searchLabel = search && conf.getBool("searchLabel", true);
  searchGroups = search && conf.getBool("searchGroups", true);
  searchJumpTypes = search && conf.getBool("searchJumpTypes", true);
  searchSustain = search && conf.getBool("searchSustain", true);
  searchJumpMap = search && conf.getBool("searchJumpMap", true);
  searchAnneal = search && conf.getBool("searchAnneal", true);
  searchSemantic = search && conf.getBool("searchSemantic", true);
  searchSemanticFrom = conf.getInt("searchSemanticFrom", 1);
  searchSkip = search && conf.getBool("searchSkip", true);
  searchSlides = search && conf.getBool("searchSlides", true);
  slideMinSteps = 1;
  searchMoves = conf.getInt("searchMoves", 100);
  searchRounds = conf.getInt("searchRounds", 2);
  searchSeed = conf.getInt("searchSeed", 1);
  searchTemp = conf.getInt("searchTemp", 3) / 10.0;
  searchTempEnd = conf.getInt("searchTempEnd", 3) / 10.0;
  searchLatePenalty = conf.getInt("searchLatePenalty", 30);
  jumpMinUses = 2;
  assembleFixed = false;
  overlapMatches = false;

  assert(compressionLevel <= 4 && compressionLevel >= 0);

  // create register dumps
  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    registerDumps.push_back(new RegisterDump(e, subsong));
  }

  if (debugRegisterDump) {
    // dump all register writes
    SafeWriter* dump = new SafeWriter;
    dump->init();
    dump->writeText(fmt::sprintf("; Song: %s\n", e->song.name));
    dump->writeText(fmt::sprintf("; Author: %s\n", e->song.author));
    writeRegisterDumps(dump, registerDumps);
    output.push_back(DivROMExportOutput("RegisterDump.txt", dump));
  }

  // write track data
  writeTrackDataTIAZip(compressionLevel, minSpanLength, maxSustain, jumpMapBits);

  // create meta data (optional)
  logD("writing track title graphics");
  SafeWriter* titleData=new SafeWriter;
  titleData->init();
  titleData->writeText(fmt::sprintf("; Name: %s\n", e->song.name));
  titleData->writeText(fmt::sprintf("; Author: %s\n", e->song.author));
  titleData->writeText(fmt::sprintf("; Album: %s\n", e->song.category));
  titleData->writeText(fmt::sprintf("; System: %s\n", e->song.systemName));
  titleData->writeText(fmt::sprintf("; Tuning: %g\n", e->song.tuning));
  titleData->writeText(fmt::sprintf("; Instruments: %d\n", e->song.insLen));
  titleData->writeText(fmt::sprintf("; Wavetables: %d\n", e->song.waveLen));
  titleData->writeText(fmt::sprintf("; Samples: %d\n\n", e->song.sampleLen));
  String title = (e->song.name.length() > 0) ?
     (e->song.name + " by " + e->song.author) :
     "furnace tracker";
  if (title.length() > 21) {
    title = title.substr(0, 18) + "...";
    logD("shortening title to %s (%d)", title, title.length());
  }
  writeTextGraphics(titleData, title.c_str());
  output.push_back(DivROMExportOutput("Track_meta.asm", titleData));
  running = false;
}

/**
 * Code scheme
 */
enum CODE_TYPE {
  STOP,            // 0 end of stream
  WRITE_REGISTERS, // 1 write registers
  VOL_INC,         // 2 increment volume
  VOL_DEC,         // 3 decrement volume
  PAUSE,           // 4 wait for duration
  SUSTAIN,         // 5 sustain for duration
  JUMP,            // 6 jump address
  BRANCH_POINT,    // 7 branch point
  SKIP,            // 8 skip forward to next block
  TAKE_DATA_JUMP,  // 9 jump to next address in data stream
  TAKE_TRACK_JUMP, // 10 jump to next address in track stream
  RETURN_LAST,     // 11 return to last jump point
  RETURN_FF,       // 12 advance to end of stream
  RETURN_NOOP,     // 13
  VELOCITY,        // 14 set velocity
  BACK             // 15 swap to the note (control, frequency) before the current one, then read a volume
};

static const std::map<CODE_TYPE, size_t> CODE_TYPE_WEIGHTS = {
  {STOP, 5},
  {WRITE_REGISTERS, 11},
  {VOL_INC, 5},
  {VOL_DEC, 3},
  {PAUSE, 0},
  {SUSTAIN, 5},
  {JUMP, 13},
  {BRANCH_POINT, 4},
  {SKIP, 1},
  {TAKE_DATA_JUMP, 2},
  {TAKE_TRACK_JUMP, 12},
  {RETURN_LAST, 4},
  {RETURN_FF, 4},
  {RETURN_NOOP, 0},
  {VELOCITY, 5},
  {BACK, 4}
};

enum CHANGE_STATE {
  NOOP,
  CHANGE
};

AlphaCode CODE_WRITE_REGISTERS(
  CHANGE_STATE cc,
  unsigned char cx,
  CHANGE_STATE fc,
  unsigned char fx,
  CHANGE_STATE vc,
  unsigned char vx, 
  unsigned char duration
) {
  return (AlphaCode) (
    (AlphaCode) WRITE_REGISTERS << 56 | 
    (AlphaCode) cc << 48 |
    (AlphaCode) cx << 40 |
    (AlphaCode) fc << 32 |
    (AlphaCode) fx << 24 |
    (AlphaCode) vc << 16 |
    (AlphaCode) vx << 8 |
    (AlphaCode) duration
  );
}

AlphaCode CODE_PAUSE(unsigned char duration) {
  return (AlphaCode) ((AlphaCode) PAUSE << 56 | duration);
}

AlphaCode CODE_SUSTAIN(unsigned char duration) {
  return (AlphaCode) ((AlphaCode) SUSTAIN << 56 | duration);
}

AlphaCode CODE_VELOCITY(int velocity) {
  return (AlphaCode) ((AlphaCode) VELOCITY << 56 | (velocity & 0xff));
}

// BACK holds only the volume (same place as in a write), not the note: that lets different note pairs match
AlphaCode CODE_BACK(unsigned char vx) {
  return (AlphaCode) ((AlphaCode) BACK << 56 | (AlphaCode) vx << 8);
}

// Fixed codes
const AlphaCode CODE_STOP = ((AlphaCode) STOP) << 56;
const AlphaCode CODE_WRITE_REGISTERS_MASK = 0xffff00ff00ff0000;
const AlphaCode CODE_WRITE_REGISTERS_000  = 0x0100000000000000; // BUGBUG: HACKY
const AlphaCode CODE_WRITE_REGISTERS_001  = 0x0100000000010000; // BUGBUG: HACKY
const AlphaCode CODE_WRITE_REGISTERS_010  = 0x0100000100000000; // BUGBUG: HACKY
const AlphaCode CODE_WRITE_REGISTERS_011  = 0x0100000100010000; // BUGBUG: HACKY
const AlphaCode CODE_WRITE_REGISTERS_100  = 0x0101000000000000; // BUGBUG: HACKY
const AlphaCode CODE_WRITE_REGISTERS_101  = 0x0101000000010000; // BUGBUG: HACKY
const AlphaCode CODE_WRITE_REGISTERS_110  = 0x0101000100000000; // BUGBUG: HACKY
const AlphaCode CODE_WRITE_REGISTERS_111  = 0x0101000100010000; // BUGBUG: HACKY
const AlphaCode CODE_VOL_INC = ((AlphaCode) VOL_INC) << 56;
const AlphaCode CODE_VOL_DEC = ((AlphaCode) VOL_DEC) << 56;
const AlphaCode CODE_PAUSE_0 = ((AlphaCode) PAUSE) << 56;
const AlphaCode CODE_SUSTAIN_0 = ((AlphaCode) SUSTAIN) << 56;
const AlphaCode CODE_VELOCITY_0 = ((AlphaCode) VELOCITY) << 56;
const AlphaCode CODE_BACK_0 = ((AlphaCode) BACK) << 56;
const AlphaCode CODE_BRANCH_POINT = ((AlphaCode) BRANCH_POINT) << 56 | 0;
const AlphaCode CODE_SKIP = ((AlphaCode) SKIP) << 56 | 0;
const AlphaCode CODE_TAKE_DATA_JUMP = ((AlphaCode) TAKE_DATA_JUMP) << 56;
const AlphaCode CODE_TAKE_TRACK_JUMP = ((AlphaCode) TAKE_TRACK_JUMP) << 56;
const AlphaCode CODE_RETURN_LAST = ((AlphaCode) RETURN_LAST) << 56;
const AlphaCode CODE_RETURN_FF = ((AlphaCode) RETURN_FF) << 56;
const AlphaCode CODE_RETURN_NOOP = ((AlphaCode) RETURN_NOOP) << 56;

AlphaCode CODE_JUMP(size_t subsong, int channel, size_t targetIndex) {
  return ((AlphaCode)JUMP << 56) | 
         ((AlphaCode)subsong << 48) |
         ((AlphaCode)channel << 40) |
         targetIndex;
}

// the target is the 40 bits below the channel (CODE_JUMP): a stream can be longer than 8192 codes before compression
size_t GET_CODE_JUMP_INDEX(const AlphaCode c) {
  return c & 0xffffffffffULL;
}

CODE_TYPE GET_CODE_TYPE(const AlphaCode code) {
  return (CODE_TYPE)(code >> 56);
}

AlphaCode GET_CODE_WRITE_REGISTERS_MASKED(const AlphaCode c) {
  return c & CODE_WRITE_REGISTERS_MASK;
}

CHANGE_STATE GET_CODE_WRITE_CC(AlphaCode c) {
  return (CHANGE_STATE) ((c >> 48) & 0xff);
}

unsigned char GET_CODE_WRITE_CX(AlphaCode c) {
  return (c >> 40) & 0x0f;
}

CHANGE_STATE GET_CODE_WRITE_FC(AlphaCode c) {
  return (CHANGE_STATE) ((c >> 32) & 0xff);
}

unsigned char GET_CODE_WRITE_FX(AlphaCode c) {
  return (c >> 24) & 0x3f;
}

CHANGE_STATE GET_CODE_WRITE_VC(AlphaCode c) {
  return (CHANGE_STATE) ((c >> 16) & 0xff);
}

unsigned char GET_CODE_WRITE_VX(AlphaCode c) {
  return (c >> 8) & 0xff;
}

unsigned char GET_CODE_WRITE_DURATION(AlphaCode c) {
  return (c & 0xff);
}

size_t GET_CODE_SUBSONG(const AlphaCode c) {
  return (c >> 48) & 0xff;
}

int GET_CODE_CHANNEL(const AlphaCode c) {
  return (c >> 40) & 0xff;
}

unsigned char GET_CODE_VELOCITY(const AlphaCode c) {
  return (c & 0xff);
}

size_t GET_ADDRESS_COMPONENTS(size_t addr) {
  return ((addr << 1) & 0xfff0) | (addr & 0x7);
}

size_t BITSTREAM_2_ADDRESS(size_t address) {
  return (address - 1) & 0x7fff;
}

size_t ADDRESS_2_BITSTREAM(size_t address) {
  return (address + 1) & 0x7fff;
}


// BUGBUG: STATS
size_t CALC_ENTROPY(const std::map<AlphaCode, size_t> &frequencyMap) {
  double entropy = 0;
  size_t totalCount = 0;
  for (auto &x : frequencyMap) {
    totalCount += x.second;
  }
  const double symbolCount = totalCount;
   for (auto &x : frequencyMap) {
    if (0 == x.first) {
      continue;
    }
    const double p = ((double) x.second) / symbolCount;
    const double logp = log2(p);
    entropy = entropy - (p * logp);
  }
 
  const double expectedBits = entropy * symbolCount;
  const double expectedBytes = expectedBits / 8;
  logD("entropy: %lf (%lf bits / %lf bytes)", entropy, expectedBits, expectedBytes);
  return ceil(expectedBits);
}

// BUGBUG: STATS
void SHOW_FREQUENCIES(const std::map<AlphaCode, size_t> &frequencyMap) {
  std::vector<std::pair<AlphaCode, size_t>> frequencies(
    frequencyMap.begin(),
    frequencyMap.end()
  );
  std::sort(
    frequencies.begin(),
    frequencies.end(),
    compareCodeFrequency
  );
  for (auto &x: frequencies) {
    logD("  %08x -> %d", x.first, x.second);
  }
}

// BUGBUG: STATS
void SHOW_CODEBOOK(
  const std::vector<CodebookEntry> &codebook,
  const std::map<AlphaCode, std::vector<bool>> &codeIndex,
  const int unencodedBits,
  AlphaCode defaultCode
) {
  size_t totalBits = 0;
  size_t totalUnencodedBits = 0;
  size_t currentLength = 0;
  size_t codeTableEntryCount = 0;
  size_t firstValueTableEntryCount = 0;
  size_t lengthTableEntryCount = 0;
  size_t totalWeight = 0;
  for (auto &entry : codebook) {
    if (entry.height == 0) {
      continue;
    }
    auto it = codeIndex.find(entry.code);
    if (it == codeIndex.end()) {
      it = codeIndex.find(defaultCode);
    }
    auto &bitvec = (*it).second;
    String huffmanCode = ".";
    if (bitvec.size() > 0) {
      for (int i = bitvec.size(); --i >= 0; ) {
        huffmanCode += bitvec.at(i) ? "1" : "0";
      }
    }
    huffmanCode += ".";
    if (currentLength == 0) {
      currentLength = entry.height;
      lengthTableEntryCount++;
      firstValueTableEntryCount++;
    } else if (currentLength < entry.height) {
      firstValueTableEntryCount++;
      lengthTableEntryCount++;
      currentLength++;
      if (currentLength < entry.height) {
        firstValueTableEntryCount++;
        lengthTableEntryCount++;
        currentLength = entry.height;
      }
    }
    codeTableEntryCount++;
    totalBits += entry.weight * entry.height;
    totalUnencodedBits += entry.weight * unencodedBits;
    totalWeight += entry.weight;
    logD("  %08x -> %d (%s) %d", entry.code, entry.weight, huffmanCode, bitvec.size());
  }
  if (currentLength == 6) {
    lengthTableEntryCount++;
    firstValueTableEntryCount++;
  }
  size_t tableEntryCount = codeTableEntryCount + firstValueTableEntryCount + lengthTableEntryCount;
  size_t totalTotalBits = totalBits + tableEntryCount * 8;
  double deltaBytes = ((double) totalUnencodedBits - (double)totalTotalBits) / 8.0;
  logD(" totalWeight: %d, totalBits: %d, unencodedBits: %d, tableEntries: %d, totalTotalBits: %d, delta: %lf", totalWeight, totalBits, totalUnencodedBits, tableEntryCount, totalTotalBits, deltaBytes);
}

// compacted encoding
void DivExportTIAZip::writeTrackDataTIAZip(int compressionLevel, int minSpanLength, int maxSustain, int jumpMapBits) {

  if (search) {
    searchEncode();
    writeDecodeOpsFile();
    writeBitstreams();
    return;
  }

  std::vector<AlphaCode> alphabet;
  std::map<AlphaCode, AlphaChar> index;
  std::map<AlphaChar, size_t> alphaCharWeights;
  buildCodeSequences(alphabet, index, alphaCharWeights);
  encodeGreedyRounds(alphabet, index, alphaCharWeights);
  writeDecodeOpsFile();
  writeBitstreams();

}

// the code sequence of every stream, from the register dumps (uses maxSustain)
void DivExportTIAZip::buildCodeSequences(
  std::vector<AlphaCode> &alphabet,
  std::map<AlphaCode, AlphaChar> &index,
  std::map<AlphaChar, size_t> &alphaCharWeights
) {
  // prepare
  codeSequences.clear();
  codeNotes.clear();
  codeSequences.resize(e->song.subsong.size() * NUM_ZIP_CHANNELS);
  codeNotes.resize(e->song.subsong.size() * NUM_ZIP_CHANNELS);

  // encode command streams
  size_t totalUncompressedSequenceSize = 0;
  std::map<AlphaCode, size_t> frequencyMap;
  for (size_t subsong = 0; subsong < registerDumps.size(); subsong++) {
    auto registerDump = registerDumps[subsong];

    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel++) {
      auto &codeSequence = codeSequences[subsong * NUM_ZIP_CHANNELS + channel];

      // get channel states
      ChannelStateSequence dumpSequence(ChannelState(0), maxSustain);
      registerDump->writeChannelStateSequence(
        0,
        -1, // channel == 0 ? AUDV0 : AUDV1,
        channel == 0 ? tiaChannel0AddressMap : tiaChannel1AddressMap,
        dumpSequence
      );

      // // BUGBUG testing
      // if (compressionLevel == 2) {
      //   ChannelStateSequence adsrStateSequence(ChannelState(0), maxSustain);
      //   ChannelState currentState(0);
      //   for (auto& n: dumpSequence.intervals) {
      //     // BUGBUG
      //     // // normalize lead voice
      //     // if (n.state.registers[0] == 12) {
      //     //   n.state.registers[0] = 0x04;
      //     //   n.state.registers[1] += 0x20;
      //     // }
      //     currentState.registers[2] = n.state.registers[2];
      //     n.state.registers[2] = 15;          
      //     logD("ADSR %d %d %d", subsong, channel, currentState.registers[2]);
      //     adsrStateSequence.updateState(currentState, n.row);
      //     adsrStateSequence.intervals.back().duration = n.duration;
      //   }
      //
      //   // convert to AlphaCode
      //   auto &adsrSequence = adsrSequences[subsong * NUM_ZIP_CHANNELS + channel];
      //   ChannelState last(adsrStateSequence.initialState);
      //   for (auto& n: adsrStateSequence.intervals) {
      //     encodeChannelStateCodes(n.state, n.duration, last, maxSustain, adsrSequence);
      //     last = n.state;
      //   }
      //   adsrSequence.emplace_back(CODE_STOP);
      //
      // //   // create frequency map
      // //   for (auto c: effectSequence) {
      // //     frequencyMap[c]++;
      // //   }
      // //   totalUncompressedSequenceSize += effectSequence.size();
      //
      // }
      
      // try to create a volume level prediction
      std::vector<VelocityInterval> velocityIntervals;
      velocityIntervals.push_back(VelocityInterval(0, 0, 0));
      ChannelState lastChannelState(dumpSequence.initialState);
      for (auto& n: dumpSequence.intervals) { 
        VelocityInterval &currentVelocity = velocityIntervals.back();
        int velocity = (compressionLevel < 2 || n.duration > 1) ? 0 : (int) n.state.registers[2] - (int) lastChannelState.registers[2];
        int step = n.duration;
        if (velocity == currentVelocity.velocity && velocity == 0) {
          currentVelocity.duration += n.duration;
          if (currentVelocity.step == 0 || step < currentVelocity.step) {
            currentVelocity.step = step;
          }
        } else if (velocity == currentVelocity.velocity && step == currentVelocity.step) {
          currentVelocity.duration += n.duration;
        } else {
          velocityIntervals.push_back(VelocityInterval(n.duration, velocity, step));
        }
        lastChannelState = n.state;
      }

      // convert to AlphaCode
      auto it = velocityIntervals.begin();
      logD("%d %d STARTING INTERVAL DURATION %d VELOCITY %d STEP %d", subsong, channel, (*it).duration, (*it).velocity, (*it).step);
      int effectiveVelocity = 0;
      int intervalDuration = 0;
      ChannelState lastState(dumpSequence.initialState);
      ChannelState currentState(dumpSequence.initialState);
      // back: the notes (control, frequency) written so far, current and the one before it
      size_t notesWritten = 0;
      unsigned char noteCx = 0, noteFx = 0, prevNoteCx = 0, prevNoteFx = 0;
      for (auto& n: dumpSequence.intervals) {
        intervalDuration += n.duration;
        if (intervalDuration > (*it).duration) {
          intervalDuration -= (*it).duration;
          it++;
          logD("%d %d NEW INTERVAL DURATION %d VELOCITY %d STEP %d NSTEPS %d", subsong, channel, (*it).duration, (*it).velocity, (*it).step, (*it).numSteps());
          effectiveVelocity = (*it).velocity;
          // if ((*it).velocity != effectiveVelocity && (*it).numSteps() > 3) { // BUGBUG: magic number
          //   effectiveVelocity = (*it).velocity;
          //   codeSequence.push_back(CODE_VELOCITY(effectiveVelocity));
          // }
        }
        currentState = n.state;
        if (effectiveVelocity != 0 && effectiveVelocity >= -1 && effectiveVelocity <= 1 && (slideMinSteps <= 1 || (*it).numSteps() >= slideMinSteps)) {
          logD("%d %d ACTIVATING EFFECT BIT", subsong, channel);
          currentState.registers[2] = 0x80 | (effectiveVelocity & 0x0f);
        }
        // BACK only after two notes since the start of the song, so state left over from a loop is never used
        bool canBack = backCommand && notesWritten >= 2;
        encodeChannelStateCodes(currentState, n.duration, lastState, effectiveVelocity, codeSequence, canBack, prevNoteCx, prevNoteFx);
        // the note each code must leave playing, for validateBitstreams
        codeNotes[subsong * NUM_ZIP_CHANNELS + channel].resize(codeSequence.size(), (currentState.registers[0] << 8) | currentState.registers[1]);
        if (currentState.registers[0] != lastState.registers[0] || currentState.registers[1] != lastState.registers[1]) {
          prevNoteCx = noteCx;
          prevNoteFx = noteFx;
          noteCx = currentState.registers[0];
          noteFx = currentState.registers[1];
          notesWritten++;
        }
        lastState = currentState;
      }
      codeSequence.emplace_back(CODE_STOP);

      // create frequency map
      for (auto c: codeSequence) {
        frequencyMap[c]++;
      }
      totalUncompressedSequenceSize += codeSequence.size();
    }
  }

  // using the initial frequency map, index all distinct codes into an "alphabet"
  alphabet.clear();
  index.clear();
  alphaCharWeights.clear();
  createAlphabet(
    frequencyMap,
    alphabet,
    index
  );

  for (auto code : alphabet) {
    CODE_TYPE type = GET_CODE_TYPE(code);
    assert(CODE_TYPE_WEIGHTS.find(type) != CODE_TYPE_WEIGHTS.end());
    alphaCharWeights[index[code]] = CODE_TYPE_WEIGHTS.at(type);
  }

  // debugging: compute basic stats
  // statistics
  logD("total codes : %d ", frequencyMap.size());
  CALC_ENTROPY(frequencyMap);

}

// the greedy encoding of every stream; with cycleLimit, encoded again until every frame is under the budget
void DivExportTIAZip::encodeGreedyRounds(
  const std::vector<AlphaCode> &alphabet,
  const std::map<AlphaCode, AlphaChar> &index,
  const std::map<AlphaChar, size_t> &alphaCharWeights
) {
  // create compressed code sequence
  // with cycleLimit, encode again until the modelled decode time of every frame is under the budget: each round
  // protects the codes whose jumps make a frame late (see applyCycleLimit)
  size_t numStreams = e->song.subsong.size() * NUM_ZIP_CHANNELS;
  protectedCodes.resize(numStreams);
  copyMaps.resize(numStreams);
  for (int round = 0; ; round++) {
  if (round > 0) {
    resetEncoding();
  }
  compressedCodeSequences.assign(numStreams, std::vector<AlphaCode>());
  trackSequences.assign(numStreams, std::vector<AlphaCode>());
  trackPositionMaps.assign(numStreams, std::map<size_t, size_t>());
  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel += 1) {
      auto &codeSequence = codeSequences[subsong * NUM_ZIP_CHANNELS + channel];
      auto &compressedCodeSequence = compressedCodeSequences[subsong * NUM_ZIP_CHANNELS + channel];
      auto &trackSequence = trackSequences[subsong * NUM_ZIP_CHANNELS + channel];
      auto &trackPositionMap = trackPositionMaps[subsong * NUM_ZIP_CHANNELS + channel];

      compressCodeSequence(
        subsong, 
        channel,
        alphabet,
        index,
        alphaCharWeights,
        branchWeight,
        codeSequence,
        compressedCodeSequence,
        trackSequence,
        trackPositionMap,
        protectedCodes[subsong * NUM_ZIP_CHANNELS + channel],
        copyMaps[subsong * NUM_ZIP_CHANNELS + channel]
      );

      validateCodeSequence(
        subsong, 
        channel,
        codeSequence,
        compressedCodeSequence,
        trackSequence
      );

      // if (compressionLevel == 2) {
      //   auto &effectSequence = codeSequences[subsong][channel + 2];
      //   auto &compressedEffectSequence = compressedCodeSequences[subsong][channel + 2];
      //   auto &spanEffectSequence = trackSequences[subsong][channel + 2];
      //   compressCodeSequence(
      //     subsong, 
      //     channel,
      //     alphabet,
      //     index,
      //     effectSequence,
      //     compressionLevel,
      //     minSpanLength * 2,
      //     compressedEffectSequence,
      //     spanEffectSequence
      //   );
      //   logD(
      //     "effect sequence size %d, compression %d, span %d", 
      //     effectSequence.size(),
      //     compressedEffectSequence.size(),
      //     spanEffectSequence.size());
      //   for (auto &n : compressedEffectSequence) {
      //     compressedCodeSequence.emplace_back(n);
      //   }
      //   for (auto &n : spanEffectSequence) {
      //     trackSequence.emplace_back(n);
      //   }
      // }

    }
  }

  // // compute frequencies
  // std::map<AlphaCode, size_t> codeFrequencies;
  // std::map<AlphaCode, size_t> codeTypeFrequencies;
  // std::map<AlphaCode, size_t> spanTypeFrequencies;
  // std::map<AlphaCode, size_t> jumpFrequencies;
  // std::map<AlphaCode, size_t> spanFrequencies;
  // std::map<AlphaCode, size_t> trackFrequencies;
  // size_t totalCodes = 0;
  // size_t totalData = 0;
  // size_t totalSpans = 0;
  // size_t totalJumps = 0;
  // size_t totalTracks = 0;
  // for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
  //   for (int channel = 0; channel < 2; channel += 1) {
  //     for (auto c : compressedCodeSequences[subsong * NUM_ZIP_CHANNELS + channel]) {
  //       codeFrequencies[c]++;
  //       totalCodes++;
  //       CODE_TYPE type = GET_CODE_TYPE(c);
  //       codeTypeFrequencies[type]++;
  //       if (type == CODE_TYPE::WRITE_REGISTERS) {
  //         CHANGE_STATE cc = GET_CODE_WRITE_CC(c);
  //         CHANGE_STATE vc = GET_CODE_WRITE_VC(c);
  //         CHANGE_STATE fc = GET_CODE_WRITE_FC(c);
  //         if (cc + vc + fc > 1) {
  //           totalData += 2;
  //         } else {
  //           totalData += 1;
  //         }
  //       } else {
  //         totalData += 1;
  //       }
  //     } 
  //     for (auto c : trackSequences[subsong * NUM_ZIP_CHANNELS + channel]) {
  //       trackFrequencies[c]++;
  //       totalTracks++;
  //       CODE_TYPE type = GET_CODE_TYPE(c);
  //       spanTypeFrequencies[type]++;
  //       if (type == CODE_TYPE::JUMP) {
  //         jumpFrequencies[c]++;
  //         totalJumps++;
  //       } else {
  //         spanFrequencies[c]++;
  //         totalSpans++;
  //       }
  //     }
  //   }
  // }

  // logD("total data: %d", totalData);
  // logD("unique jumps: %d/%d", jumpFrequencies.size(), totalJumps);
  // CALC_ENTROPY(jumpFrequencies);
  // logD("unique spans: %d/%d", spanFrequencies.size(), totalSpans);
  // CALC_ENTROPY(spanFrequencies);
  // logD("unique codes: %d/%d", codeFrequencies.size(), totalCodes);
  // CALC_ENTROPY(codeFrequencies);
  // logD("unique tracks: %d/%d", trackFrequencies.size(), totalTracks);
  // CALC_ENTROPY(trackFrequencies);
  // logD("data stream types");
  // SHOW_FREQUENCIES(codeTypeFrequencies);
  // logD("span types");
  // SHOW_FREQUENCIES(spanTypeFrequencies);

  assembleBitstreams();
  validateBitstreams();
  if (!cycleLimit) {
    break;
  }
  String report;
  size_t added = applyCycleLimit(report);
  logI("tiazip cycle limit round %d: %s", round, report);
  if (added == 0 || round >= 400) {
    break;
  }
  }

}

void DivExportTIAZip::compressCodeSequence(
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
) {
  logD("compressing subsong %d channel %d, code sequence size %d", subsong, channel, codeSequence.size());

  trackSequence.reserve(codeSequence.size());
  compressedCodeSequence.reserve(codeSequence.size());

  std::vector<AlphaChar> alphaSequence;
  alphaSequence.reserve(codeSequence.size());         

  // copy string into alphabet
  for (auto code : codeSequence) {
    AlphaChar c = index.at(code);
    alphaSequence.emplace_back(c);
  }

  // create suffix tree 
  SuffixTree *root = createSuffixTree(
    alphabet,
    alphaSequence
  );

  // copyMap[i] -> index of leftmost copy of alphaSequence[i]
  std::vector<size_t> copyMap; 
  copyMap.resize(alphaSequence.size());

  // branch frequency
  std::vector<std::map<size_t, size_t>> branchFrequencyMap;
  branchFrequencyMap.resize(alphaSequence.size());

  // estimate total sequence weight (in bits)
  std::vector<size_t> alphaSequenceWeight;
  alphaSequenceWeight.resize(alphaSequence.size());
  for (size_t i = 0; i < alphaSequence.size(); i++) {
    alphaSequenceWeight[i] = alphaCharWeights.at(alphaSequence[i]);
  }

  // greedily find spans to compress with 
  std::vector<Span> spans;
  Span currentSpan((int)subsong, channel, 0, 0);
  Span nextSpan((int)subsong, channel, 0, 0);
  for (size_t i = 0; i < alphaSequence.size(); ) {
    root->find_prior(i, alphaSequence, nextSpan);
    if (!protect.empty() && nextSpan.length > 0) {
      // cycle limit: a protected code (by its leftmost copy) must always be followed by the code after it, so the
      // player passes it without a branch point. No copy may start right after one, nor end on one.
      if (i > 0 && protect.count(copyMap[i - 1]) && nextSpan.start != copyMap[i - 1] + 1) {
        nextSpan.length = 0;
      }
      while (nextSpan.length > 0 && protect.count(copyMap[nextSpan.start + nextSpan.length - 1])) {
        nextSpan.length--;
      }
    }
    size_t spanWeight = 0;
    size_t nextSpanEnd = nextSpan.start + nextSpan.length;
    for (size_t j = nextSpan.start; j < nextSpanEnd; j++) {
      spanWeight += alphaSequenceWeight[j];
    }
    if (compressionLevel > 0 && spanWeight > branchWeight && nextSpan.length > minSpanLength) { 
      // use prior span
      if (currentSpan.length > 0) {
        spans.emplace_back(currentSpan);
      }
      spans.emplace_back(nextSpan);
      for (size_t j = nextSpan.start; j < nextSpanEnd; j++, i++) {
        // traversing the prior span, duplicate the copy map
        size_t nextCodeAddr = copyMap[j];
        copyMap[i] = nextCodeAddr;
        if (i > 0) {
          size_t lastCodeAddr = copyMap[i - 1];
          branchFrequencyMap[lastCodeAddr][nextCodeAddr]++;
        }
      }
      currentSpan.start = i;
      currentSpan.length = 0;

    } else {
      // continue current span
      if (i > 0) {
        size_t lastCodeAddr = copyMap[i - 1];
        branchFrequencyMap[lastCodeAddr][i]++;
      }
      copyMap[i] = i;
      currentSpan.length++;
      i++;

    }
  }
  if (currentSpan.length > 0) {
    logD("last span %d, %d - copy end %d", currentSpan.start, currentSpan.length, copyMap[copyMap.size() - 1]);
    spans.emplace_back(currentSpan);
  }

  copyMapOut = copyMap;

  // prune all the trivial branch frequencies
  logD("prune trivial branches");
  std::vector<size_t> skipMap;
  skipMap.resize(branchFrequencyMap.size(), 0);
  for (size_t i = 0; i < branchFrequencyMap.size() - 1; i++) {
    auto &branchFrequencies = branchFrequencyMap[i];
    size_t maxFreq = 0;
    size_t skipIndex = copyMap[i + 1];
    size_t nextIndex = i + 1;
    for (auto &x: branchFrequencies) {
      if (x.first != nextIndex && x.second > maxFreq) {
        maxFreq = x.second;
        skipIndex = x.first;
      } 
    }
    skipMap[i] = skipIndex;
  }

  // no longer need suffix tree
  delete root;

  logD("labeling sequence");
  std::vector<size_t> labels;
  labels.resize(alphaSequence.size());
  size_t end = 0;
  size_t totalGoto = 0;
  for (auto &span: spans) {
    size_t spanEnd = span.start + span.length;
    bool repeatSpan = end > span.start;
    // traverse span
    for (size_t i = span.start; i < spanEnd; i++) {
      size_t leftmostCodeIndex = copyMap[end];
      if (!repeatSpan) {
        AlphaCode c = codeSequence[i];
        labels[i] = compressedCodeSequence.size();
        if (c == CODE_STOP) {
          logD("writing stop @%d %d", i, end);
          // write stop
          compressedCodeSequence.emplace_back(CODE_BRANCH_POINT);
          trackSequence.emplace_back(CODE_STOP);
          break;

        } else {
          // write regular
          logD("%d|%d write %016x at %d", end, leftmostCodeIndex, c, compressedCodeSequence.size());
          compressedCodeSequence.emplace_back(c);
        }
      } else {
        logD("%d|%d ...", end, leftmostCodeIndex);
      }
      end++;
      assert (end < copyMap.size());
      size_t nextCodeIndex = copyMap[end];
      auto& branchTable = branchFrequencyMap[leftmostCodeIndex];
      if (nextCodeIndex == leftmostCodeIndex + 1 && branchTable.size() < 2) {
        continue;
      }
      size_t skipCodeIndex = skipMap[leftmostCodeIndex];
      if (branchTable.size() < 2) {
        logD("force goto");
        totalGoto++;
      }
      if (!repeatSpan) {
        compressedCodeSequence.emplace_back(branchTable.size() < 2 ? CODE_TAKE_DATA_JUMP : CODE_BRANCH_POINT);
        compressedCodeSequence.emplace_back(CODE_JUMP(subsong, channel, skipCodeIndex));
        for (auto &x: branchTable) {
          String mods = "";
          if (x.first == skipCodeIndex) {
            mods += "*";
          }
          if (x.first == nextCodeIndex) {
            mods += "<";
          }
          if (x.first == leftmostCodeIndex + 1) {
            mods += "+";
          }
          logD("%d: -> %d (freq %d) %s", leftmostCodeIndex, x.first, x.second, mods);
        }
      }
      if (branchTable.size() > 1) {
        if (nextCodeIndex == skipCodeIndex) {
          trackSequence.emplace_back(CODE_TAKE_DATA_JUMP);
          logD("%d|%d use goto %d from %d", end-1, leftmostCodeIndex, nextCodeIndex, labels[leftmostCodeIndex] + 1);
        } else if (nextCodeIndex == leftmostCodeIndex + 1) {
          trackSequence.emplace_back(CODE_SKIP);
          logD("%d|%d use skip", end-1, leftmostCodeIndex);
        } else {
          trackSequence.emplace_back(CODE_TAKE_TRACK_JUMP);
          trackSequence.emplace_back(CODE_JUMP(subsong, channel, nextCodeIndex));
          logD("%d|%d use jump %d ", end-1, leftmostCodeIndex, nextCodeIndex);
        }
      }
    }
  }

  logD("total force gotos %d", totalGoto);
  // rewrite jump addresses
  for (size_t i = 0; i < compressedCodeSequence.size(); i++) {
    AlphaCode c = compressedCodeSequence[i];
    if (GET_CODE_TYPE(c) == CODE_TYPE::JUMP) {
      size_t index = labels[GET_CODE_JUMP_INDEX(c)];
      c = CODE_JUMP(subsong, channel, index);
      compressedCodeSequence[i] = c;
    }
  }
  for (size_t i = 0; i < trackSequence.size(); i++) {
    AlphaCode c = trackSequence[i];
    if (GET_CODE_TYPE(c) == CODE_TYPE::JUMP) {
      size_t index = labels[GET_CODE_JUMP_INDEX(c)];
      c = CODE_JUMP(subsong, channel, index);
      trackSequence[i] = c;
    } else if (GET_CODE_TYPE(c) == CODE_TYPE::WRITE_REGISTERS) {
      logD("bad code @%d", i);
      assert(false);
    }
  }

  rewriteReturns(compressedCodeSequence, trackSequence, trackPositionMap);
}

// rewrite track jumps as returns where the player's return points already hold the target
void DivExportTIAZip::rewriteReturns(
  std::vector<AlphaCode> &compressedCodeSequence,
  std::vector<AlphaCode> &trackSequence,
  std::map<size_t, size_t> &trackPositionMap
) {
  // rewrite jumps as returns where possible
  size_t maxIndex= 0;
  size_t returnIndex = 0;
  size_t nextReadIndex = 0;
  size_t nextSpanIndex = 0;
  // no jump taken yet: the player's return pointers then hold the stream start, where a return would
  // skip a jump pointer that is not there, so a jump may only become a return after the first jump
  bool returnSet = false;
  while (true) {
    assert(nextReadIndex < compressedCodeSequence.size());
    AlphaCode c = compressedCodeSequence[nextReadIndex++];
    if (c == CODE_TAKE_DATA_JUMP) {
      // inline jump
      c = compressedCodeSequence[nextReadIndex++];
      size_t jumpIndex = GET_CODE_JUMP_INDEX(c);
      returnIndex = nextReadIndex;
      returnSet = true;
      if (returnIndex >= maxIndex) {
        maxIndex = returnIndex;
      }
      nextReadIndex = jumpIndex;
      continue;

    } else if (c != CODE_BRANCH_POINT) {
      continue;
    }

    assert(nextSpanIndex < trackSequence.size());
    AlphaCode s = trackSequence[nextSpanIndex++];
    if (s == CODE_STOP) {
      break;

    } else if (s == CODE_SKIP) {
      nextReadIndex++;

    } else if (s == CODE_TAKE_DATA_JUMP) {
      // decisioned inline jump
      c = compressedCodeSequence[nextReadIndex++];
      size_t jumpIndex = GET_CODE_JUMP_INDEX(c);
      returnIndex = nextReadIndex;
      returnSet = true;
      if (returnIndex >= maxIndex) {
        maxIndex = returnIndex;
      }
      nextReadIndex = jumpIndex;

    } else  if (s == CODE_RETURN_FF) {
        nextReadIndex = maxIndex;
        nextSpanIndex++;

    } else if (s == CODE_RETURN_LAST) {
        nextReadIndex = returnIndex;
        nextSpanIndex++;

    } else if (s == CODE_TAKE_TRACK_JUMP) {
      s = trackSequence[nextSpanIndex];
      assert(GET_CODE_TYPE(s) == CODE_TYPE::JUMP);
      size_t jumpIndex = GET_CODE_JUMP_INDEX(s);
      if (returnSet && jumpIndex == returnIndex) {
        trackSequence[nextSpanIndex-1] = CODE_RETURN_LAST;
        trackSequence[nextSpanIndex] = CODE_RETURN_NOOP;
        logD("rewriting to return last from %d to %d", nextReadIndex-1, returnIndex);

      } else if (returnSet && returnFF && jumpIndex == maxIndex) {
        trackSequence[nextSpanIndex-1] = CODE_RETURN_FF;
        trackSequence[nextSpanIndex] = CODE_RETURN_NOOP;
        logD("rewriting to return front from %d to %d", nextReadIndex-1, maxIndex);

      } else {
        trackPositionMap[nextSpanIndex] = nextReadIndex; // track jumps do not advance data stream
        returnIndex = nextReadIndex + 1;
        returnSet = true;
        if (returnIndex >= maxIndex) {
          maxIndex = returnIndex;
        }
      }
      nextReadIndex = jumpIndex;
      nextSpanIndex++;

    } else {
      logD("bad code %08x", s);
      assert(false);
    }
  }
}

// A codebook the player reads through CONTROL_TABLE or CONTROL_FREQUENCY_TABLE (jsr audio_stream_read_symbol) needs
// codes of 1 bit or more: read_symbol always reads a bit, and a book with no code lengths writes no table entries,
// so its label is the next book's. A book with one symbol gets a 1-bit code there (a book read by its own macro
// keeps 0 bits: writeCodebookMacro loads its one symbol with lda #).
static HuffmanTree *oneBitAtLeast(HuffmanTree *tree, std::vector<CodebookEntry> &codebook) {
  if (tree == NULL || codebook.size() != 1 || codebook.at(0).height != 0) {
    return tree;
  }
  delete tree;
  codebook.at(0).height = 1;
  return buildHuffmanTreeFromCodebook(codebook);
}

void DivExportTIAZip::assembleBitstreams()
{

  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel += 1) {
      auto &compressedCodeSequence = compressedCodeSequences[subsong * NUM_ZIP_CHANNELS + channel];
      auto &trackSequence = trackSequences[subsong * NUM_ZIP_CHANNELS + channel];

      // update code frequencies
      for (size_t i = 0; i < compressedCodeSequence.size(); i++) {
        AlphaCode c = compressedCodeSequence[i];
        CODE_TYPE type = GET_CODE_TYPE(c);
        if (c == CODE_BRANCH_POINT) {
          dataCommandFrequencyMap[CODE_BRANCH_POINT]++;

        } else if (c == CODE_TAKE_DATA_JUMP) {
          dataCommandFrequencyMap[CODE_TAKE_DATA_JUMP]++;

        } else if (type == CODE_TYPE::VOL_DEC) {
          dataCommandFrequencyMap[CODE_VOL_DEC]++;

        } else if (type == CODE_TYPE::VOL_INC) {
          dataCommandFrequencyMap[CODE_VOL_INC]++;

        } else if (type == CODE_TYPE::PAUSE) {
          dataCommandFrequencyMap[CODE_PAUSE_0]++;
          unsigned char duration = GET_CODE_WRITE_DURATION(c);
          durationFrequencyMap[(AlphaCode)duration]++;

        } else if (type == CODE_TYPE::SUSTAIN) {
          dataCommandFrequencyMap[CODE_SUSTAIN_0]++;
          unsigned char duration = GET_CODE_WRITE_DURATION(c);
          durationFrequencyMap[(AlphaCode)duration]++;

        } else if (type == CODE_TYPE::VELOCITY) {
          dataCommandFrequencyMap[CODE_VELOCITY_0]++;
          unsigned char velocity = GET_CODE_VELOCITY(c);
          velocityFrequencyMap[(AlphaCode)velocity]++;          

        } else if (type == CODE_TYPE::BACK) {
          dataCommandFrequencyMap[CODE_BACK_0]++;
          volumeFrequencyMap[GET_CODE_WRITE_VX(c)]++;

        } else if (type == CODE_TYPE::WRITE_REGISTERS) {
          AlphaCode ac = GET_CODE_WRITE_REGISTERS_MASKED(c); 
          dataCommandFrequencyMap[ac]++;
          CHANGE_STATE cc = GET_CODE_WRITE_CC(c);
          if (cc == CHANGE_STATE::CHANGE) {
            unsigned char cx = GET_CODE_WRITE_CX(c);
            controlFrequencyMap[cx]++;
            initialControlMap[channel][cx]++;

          }
          CHANGE_STATE fc = GET_CODE_WRITE_FC(c);
          if (fc == CHANGE_STATE::CHANGE) {
            unsigned char fx = GET_CODE_WRITE_FX(c);
            unsigned char cx = GET_CODE_WRITE_CX(c);
            initialFrequencyMap[cx][fx]++;
          }
          CHANGE_STATE vc = GET_CODE_WRITE_VC(c);
          if (vc == CHANGE_STATE::CHANGE) {
            unsigned char vx = GET_CODE_WRITE_VX(c);
            volumeFrequencyMap[vx]++;
          }
          unsigned char duration = GET_CODE_WRITE_DURATION(c);
          assert(duration == 1);
        } else if (type == CODE_TYPE::JUMP) {
          gotoFrequencyMap[c]++;
          jumpFrequencyMap[c]++;
        } else {
          logD("bad code %08x", c);
          assert(false);
        }
      }

      // update jump frequencies
      for (size_t j = 0; j < trackSequence.size(); j++) {
        AlphaCode trackCommandCode = trackSequence[j];
        CODE_TYPE type = GET_CODE_TYPE(trackCommandCode);
        if (type == CODE_TYPE::JUMP) {
          jumpFrequencyMap[trackCommandCode]++;
        } else if (type != CODE_TYPE::RETURN_NOOP) {
          trackCommandFrequencyMap[trackCommandCode]++;
        }
      }
    }
  }
  logD("goto dictionary size: %d", gotoFrequencyMap.size());
  SHOW_FREQUENCIES(gotoFrequencyMap);

  // logD("byte dictionary size: %d", byteFrequencyMap.size());
  // SHOW_FREQUENCIES(byteFrequencyMap);
  logD("jump dictionary size: %d", jumpFrequencyMap.size());
  SHOW_FREQUENCIES(jumpFrequencyMap);
  std::priority_queue<std::pair<AlphaCode, size_t>, std::vector<std::pair<AlphaCode, size_t>>, CompareFrequencies> jumpHeap;
  for (auto &x:jumpFrequencyMap) {
    if (x.second == 1 || x.second < (size_t)jumpMinUses) {
      continue;
    }
    jumpHeap.emplace(x);
  }
  std::map<AlphaCode, size_t> jumpMap;
  while (!jumpHeap.empty()) {
    auto node = jumpHeap.top();
    jumpHeap.pop();
    logD("jump map consider: addr:%d weight:%d %d", node.first, node.second, jumpHeap.size());
    if (node.second <= 1) {
      logD("skip trivial");
      continue;
    }
    size_t index = jumpHeap.size();
    if (index >= (1 << jumpMapBits)) {
      logD("skip full");
      continue;
    }
    logD("emplace");
    jumpMap[node.first] = index;
  }
  logD("jump map size: %d", jumpMap.size());
  SHOW_FREQUENCIES(jumpMap);
  logD("duration dictionary size: %d", durationFrequencyMap.size());
  SHOW_FREQUENCIES(durationFrequencyMap);

  // encode bitstreams
  size_t maxHuffmanCodes = 128;
  size_t minWeight = 0;
  size_t maxBits = 7;


  logD("code tree");
  logD("data stream command dictionary size: %d", dataCommandFrequencyMap.size());
  SHOW_FREQUENCIES(dataCommandFrequencyMap);
  dataCommandCodeTree = buildHuffmanTree(dataCommandFrequencyMap, maxHuffmanCodes, minWeight, maxBits, CODE_WRITE_REGISTERS_000, dataCommandCodebook);
  dataCommandCodeTree->buildIndex(dataCommandCodes);
  SHOW_CODEBOOK(dataCommandCodebook, dataCommandCodes, 3, CODE_WRITE_REGISTERS_000);

  logD("span tree");
  logD("span dictionary size: %d", trackCommandFrequencyMap.size());
  SHOW_FREQUENCIES(trackCommandFrequencyMap);
  trackCommandTree = buildHuffmanTree(trackCommandFrequencyMap, maxHuffmanCodes, minWeight, maxBits, 0, trackCommandCodebook);
  trackCommandTree->buildIndex(trackCommandCodes);
  SHOW_CODEBOOK(trackCommandCodebook, trackCommandCodes, 3, 0);

  logD("control tree");
  controlTree = buildHuffmanTree(controlFrequencyMap, maxHuffmanCodes, minWeight, maxBits, 0, controlCodebook);
  controlTree->buildIndex(controlCodes);
  SHOW_CODEBOOK(controlCodebook, controlCodes, 4, 0);

  logD("jump type tree");
  if (branchPointerOptimization) {
    // jumpTypeFrequencyMap = {
    //   {JUMP_POINTER_TYPE::SHORT, 100},
    //   {JUMP_POINTER_TYPE::INDEX, 200},
    //   {JUMP_POINTER_TYPE::LONG, 50}
    // };
    // BUGBUG: make configurable...
    jumpTypeFrequencyMap = {
      {JUMP_POINTER_TYPE::SHORT, 200},
      {JUMP_POINTER_TYPE::INDEX, 100},
      {JUMP_POINTER_TYPE::LONG, 50}
    };
  } else {
    jumpTypeFrequencyMap = {
      {JUMP_POINTER_TYPE::INDEX, 100},
      {JUMP_POINTER_TYPE::LONG, 100}
    };
  }
  if (!jumpTypeWeights.empty()) {
    // search: the weights it chose (finding 6)
    jumpTypeFrequencyMap = jumpTypeWeights;
  }
  logD("jump type dictionary size: %d", jumpTypeFrequencyMap.size());
  SHOW_FREQUENCIES(jumpTypeFrequencyMap);
  jumpTypeCodeTree = buildHuffmanTree(jumpTypeFrequencyMap, maxHuffmanCodes, minWeight, maxBits, 0, jumpTypeCodebook);
  jumpTypeCodeTree->buildIndex(jumpTypeCodes);
  SHOW_CODEBOOK(jumpTypeCodebook, jumpTypeCodes, 2, 0);

  logD("merging frequency trees");
  if (searchGroups && compressionLevel > 2) {
    computeMergedFrequenciesSearch();
  } else {
    computeMergedFrequenciesDefault();
  }
  //computeMergedFrequenciesDynamic();
  // build Huffman trees
  for (auto &x: mergedFrequencyMap) {
    logD("merged frequency tree %d", x.first);
    mergedFrequencyTrees[x.first] = buildHuffmanTree(x.second, maxHuffmanCodes, minWeight, maxBits, 0, mergedFrequencyCodebooks[x.first]);
    if (mergedFrequencyMap.size() > 1) {
      // read through CONTROL_FREQUENCY_TABLE
      mergedFrequencyTrees[x.first] = oneBitAtLeast(mergedFrequencyTrees[x.first], mergedFrequencyCodebooks[x.first]);
    }
    mergedFrequencyTrees[x.first]->buildIndex(mergedFrequencyCodes[x.first]);
    SHOW_CODEBOOK(mergedFrequencyCodebooks[x.first], mergedFrequencyCodes[x.first], 5, 0);
  }
  // build Huffman trees
  for (auto &x: mergedControlMap) {
    logD("merged control tree %d", x.first);
    mergedControlTrees[x.first] = buildHuffmanTree(x.second, maxHuffmanCodes, minWeight, maxBits, 0, mergedControlCodebooks[x.first]);
    if (mergedControlMap.size() > 1) {
      // read through CONTROL_TABLE
      mergedControlTrees[x.first] = oneBitAtLeast(mergedControlTrees[x.first], mergedControlCodebooks[x.first]);
    }
    mergedControlTrees[x.first]->buildIndex(mergedControlCodes[x.first]);
    SHOW_CODEBOOK(mergedControlCodebooks[x.first], mergedControlCodes[x.first], 5, 0);
  }

  logD("volume tree");
  volumeTree = buildHuffmanTree(volumeFrequencyMap, maxHuffmanCodes, minWeight, maxBits, 0, volumeCodebook);
  volumeTree->buildIndex(volumeCodes);
  SHOW_CODEBOOK(volumeCodebook, volumeCodes, 4, 0);

  logD("duration tree");
  durationTree = buildHuffmanTree(durationFrequencyMap, maxHuffmanCodes, minWeight, maxBits, 0, durationCodebook);
  durationTree->buildIndex(durationCodes);
  SHOW_CODEBOOK(durationCodebook, durationCodes, 4, 0);

  logD("velocity tree");
  velocityTree = buildHuffmanTree(velocityFrequencyMap, maxHuffmanCodes, minWeight, maxBits, 0, velocityCodebook);
  if (NULL != velocityTree) {
    velocityTree->buildIndex(velocityCodes);
  }
  SHOW_CODEBOOK(velocityCodebook, velocityCodes, 4, 0);

  std::map<JUMP_POINTER_TYPE, size_t> jumpTypeFrequencies;

  // assemble bitstreams
  size_t streamDataOffset = (baseDataOffset << 3);
  dataStreams.resize(e->song.subsong.size() * NUM_ZIP_CHANNELS);
  trackStreams.resize(e->song.subsong.size() * NUM_ZIP_CHANNELS);
  jumpTableAddresses.resize(jumpMap.size());

  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel += 1) {
      // produce data stream
      logD("encoding data stream for %d %d", subsong, channel);
      auto &compressedCodeSequence = compressedCodeSequences[subsong * NUM_ZIP_CHANNELS + channel];
      auto &trackPositionMap = trackPositionMaps[subsong * NUM_ZIP_CHANNELS + channel];
    
      // initial jump assignments
      std::vector<JUMP_POINTER_TYPE> jumpTypeAssignments;
      jumpTypeAssignments.resize(compressedCodeSequence.size());
      for (size_t i = 0; i < compressedCodeSequence.size(); i++) {
        AlphaCode code = compressedCodeSequence.at(i);
        if (GET_CODE_TYPE(code) != CODE_TYPE::JUMP) {
          continue;
        }
        JUMP_POINTER_TYPE jumpType = branchPointerOptimization ?
          JUMP_POINTER_TYPE::SHORT : JUMP_POINTER_TYPE::LONG;
        if (jumpMap.find(code) != jumpMap.end()) {
          jumpType = JUMP_POINTER_TYPE::INDEX;
        }
        logD("JUMP INIT %d = %d", i, (int)jumpType);
        jumpTypeAssignments[i] = jumpType;    
      }

      std::vector<size_t> positionMap;
      Bitstream *dataStream = NULL;
      while (dataStream == NULL) {
        std::vector<size_t> tooBigJumps;
        dataStream = assembleDatastream(
          compressedCodeSequence,
          jumpTypeAssignments,
          jumpMap,
          channel,
          streamDataOffset,
          positionMap,
          tooBigJumps
        );
        if (tooBigJumps.size() > 0) {
          logD("found %d too big jumps, will try again", tooBigJumps.size());
          delete dataStream;
          dataStream = NULL;
          for (auto x : tooBigJumps) {
            logD("replacing jump at %d", x);
            jumpTypeAssignments[x] = JUMP_POINTER_TYPE::LONG;
          }
        }
      }
        
      dataStreams[subsong * NUM_ZIP_CHANNELS + channel] = dataStream;

      for (size_t i = 0; i < compressedCodeSequence.size(); i++) {
        AlphaCode code = compressedCodeSequence.at(i);
        if (GET_CODE_TYPE(code) != CODE_TYPE::JUMP) {
          continue;
        }
        jumpTypeFrequencies[jumpTypeAssignments[i]]++;
      }

      // produce track stream
      logD("encoding track stream for %d %d", subsong, channel);
      auto &trackSequence = trackSequences[subsong * NUM_ZIP_CHANNELS + channel];
      Bitstream *trackStream = new Bitstream(blockSize);
      trackStreams[subsong * NUM_ZIP_CHANNELS + channel] = trackStream;
      for (size_t i = 0; i < trackSequence.size(); i++) {
        AlphaCode s = trackSequence[i];
        CODE_TYPE type = GET_CODE_TYPE(s);
        size_t startPosition = trackStream->position();

        if (s == CODE_STOP) {
          logD("SPAN %d %d %08x - STOP", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()));
          trackStream->writeBits(trackCommandCodes.at(CODE_STOP));

        } else if (s == CODE_RETURN_LAST) {
          logD("SPAN %d %d %08x - RETURN_LAST", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()));
          trackStream->writeBits(trackCommandCodes.at(CODE_RETURN_LAST));          

        } else if (s == CODE_RETURN_FF) {
          logD("SPAN %d %d %08x - RETURN_FF", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()));
          trackStream->writeBits(trackCommandCodes.at(CODE_RETURN_FF));
        
        } else if (s == CODE_RETURN_NOOP) {
          // pass

        } else if (s == CODE_SKIP) {
          logD("SPAN %d %d %08x - SKIP(%d)", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()), i);
          trackStream->writeBits(trackCommandCodes.at(CODE_SKIP));

        } else if (s == CODE_TAKE_DATA_JUMP) {
          logD("SPAN %d %d %08x - DATA_JUMP(%d)", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()), i);
          trackStream->writeBits(trackCommandCodes.at(CODE_TAKE_DATA_JUMP));

        } else if (s == CODE_TAKE_TRACK_JUMP) {
          logD("SPAN %d %d %08x - TRACK_JUMP(%d)", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()), i);
          trackStream->writeBits(trackCommandCodes.at(CODE_TAKE_TRACK_JUMP));
          i++;
          s = trackSequence[i];

          auto ij = jumpMap.find(s);
          if (ij != jumpMap.end()) {
            jumpTypeFrequencies[JUMP_POINTER_TYPE::INDEX]++;

            size_t index = (*ij).second;
            logD("SPAN %d %d %08x - JUMP INDEX %08x", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()), index);
            trackStream->writeBits(jumpTypeCodes.at(JUMP_POINTER_TYPE::INDEX));
            trackStream->writeBits(index, addressIndexBits);

          } else if (branchPointerOptimization) {
            // figure out short versus long jump bytes
            size_t targetPosition = GET_CODE_JUMP_INDEX(s);
            size_t targetAddress = BITSTREAM_2_ADDRESS(positionMap[targetPosition]);
            size_t sourcePosition = trackPositionMap.at(i);
            size_t sourceAddress = BITSTREAM_2_ADDRESS(positionMap[sourcePosition]);
            size_t targetAddressBytes = targetAddress >> 3;
            size_t sourceAddressBytes = sourceAddress >> 3;
            long distanceBytes = targetAddressBytes - sourceAddressBytes;
            if (distanceBytes >= -128 && distanceBytes <= 127) {
              jumpTypeFrequencies[JUMP_POINTER_TYPE::SHORT]++;
              // short jump
              size_t shiftAddr = targetAddress & 0x07;
              size_t shortJump = ((0xff & distanceBytes) << 3) | shiftAddr;
              logD("SPAN %d %d %08x - JUMP SHORT data stream %d -> %d source %08x -> target %08x (distance %d) code %08x", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()), sourcePosition, targetPosition, sourceAddress, targetAddress, distanceBytes, shortJump);
              trackStream->writeBits(jumpTypeCodes.at(JUMP_POINTER_TYPE::SHORT));
              trackStream->writeBits(shortJump, 11);

            } else {
              jumpTypeFrequencies[JUMP_POINTER_TYPE::LONG]++;
              // long jump
              logD("SPAN %d %d %08x - JUMP LONG %08x", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()), targetAddress);
              trackStream->writeBits(jumpTypeCodes.at(JUMP_POINTER_TYPE::LONG));
              trackStream->writeBits(targetAddress, addressBits);

            }

          } else {
            jumpTypeFrequencies[JUMP_POINTER_TYPE::LONG]++;
            size_t address = GET_CODE_JUMP_INDEX(s);
            size_t targetAddress = BITSTREAM_2_ADDRESS(positionMap[address]);
            logD("SPAN %d %d %08x - JUMP LONG %08x", subsong, channel, GET_ADDRESS_COMPONENTS(trackStream->position()), address);
            trackStream->writeBits(jumpTypeCodes.at(JUMP_POINTER_TYPE::LONG));
            trackStream->writeBits(targetAddress, addressBits);

          }
        } else {
          logD("bad code %08x", s);
          assert(false);

        }

      }

      // build jump addresses
      for (auto& x : jumpMap) {
        if (subsong != GET_CODE_SUBSONG(x.first)) {
          continue;
        }
        if (channel != GET_CODE_CHANNEL(x.first)) {
          continue;
        }
        size_t jumpIndex = GET_CODE_JUMP_INDEX(x.first);
        jumpTableAddresses[x.second] = BITSTREAM_2_ADDRESS(positionMap[jumpIndex]);
      }

      streamDataOffset += (dataStream->bytesUsed() << 3);

    }
  }

  lastJumpTypeCounts.clear();
  for (auto &x : jumpTypeFrequencies) {
    lastJumpTypeCounts[(AlphaCode)x.first] = x.second;
  }
  // emit jump type frequencies
  logD("JUMP TYPE FREQUENCIES");
  size_t jumpTypebits = 0;
  size_t shortFreq = jumpTypeFrequencies[JUMP_POINTER_TYPE::SHORT];
  size_t shortBits = shortFreq * (11 + 2);
  logD("JUMP SHORT: %d - %d bits", shortFreq, shortBits);
  size_t indexFreq = jumpTypeFrequencies[JUMP_POINTER_TYPE::INDEX];
  size_t indexBits = indexFreq * (addressIndexBits + 1);
  logD("JUMP INDEX: %d - %d bits", indexFreq, indexBits);
  size_t longFreq = jumpTypeFrequencies[JUMP_POINTER_TYPE::LONG];
  size_t longBits = longFreq * (addressBits + 2);
  logD("JUMP LONG: %d - %d bits", longFreq, longBits);

  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel += 1) {
      logD("DATA %d %d size: %d", subsong, channel, dataStreams[subsong * NUM_ZIP_CHANNELS + channel]->size());
      logD("TRACK %d %d size: %d", subsong, channel, trackStreams[subsong * NUM_ZIP_CHANNELS + channel]->size());
    }
  }

}

Bitstream * DivExportTIAZip::assembleDatastream(
  const std::vector<AlphaCode> &compressedCodeSequence,
  const std::vector<JUMP_POINTER_TYPE> &jumpTypeAssignments,
  const std::map<AlphaCode, size_t> &jumpMap,
  const int channel,
  const size_t streamDataOffset,
  std::vector<size_t> &positionMap,
  std::vector<size_t> &tooBigJumps
)
{
  Bitstream *dataStream = new Bitstream(blockSize);
  // map from data stream position to sequence position and target address
  std::map<size_t, std::pair<size_t, size_t>> jumpRevisionMap;
  positionMap.resize(compressedCodeSequence.size());
  for (size_t i = 0; i < compressedCodeSequence.size(); i++) {
    AlphaCode c = compressedCodeSequence[i];
    size_t startPosition = dataStream->position();
    size_t streamPosition = startPosition + streamDataOffset;
    positionMap[i] = streamPosition;
    CODE_TYPE type = GET_CODE_TYPE(c);
    switch (type) {
      case CODE_TYPE::BRANCH_POINT: {
        logD("DATA %d@%08x - BRANCH_POINT", i, GET_ADDRESS_COMPONENTS(dataStream->position()));
        dataStream->writeBits(dataCommandCodes.at(CODE_BRANCH_POINT));
        break;
      }

      case CODE_TYPE::TAKE_DATA_JUMP: {
        logD("DATA %d@%08x - TAKE_DATA_JUMP", i, GET_ADDRESS_COMPONENTS(dataStream->position()));
        dataStream->writeBits(dataCommandCodes.at(CODE_TAKE_DATA_JUMP));
        break;
      }

      case CODE_TYPE::WRITE_REGISTERS: {
        AlphaCode ac = GET_CODE_WRITE_REGISTERS_MASKED(c); 
        logD("DATA %d@%08x - WRITE_REGISTERS",i,  GET_ADDRESS_COMPONENTS(dataStream->position()));
        dataStream->writeBits(dataCommandCodes.at(ac));
        CHANGE_STATE cc = GET_CODE_WRITE_CC(c);
        if (cc == CHANGE_STATE::CHANGE) {
          unsigned char cx = GET_CODE_WRITE_CX(c);
          logD("DATA %d@%08x - CX %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), cx);
          dataStream->writeBits(mergedControlCodes.at(channel).at(cx));
        }
        CHANGE_STATE fc = GET_CODE_WRITE_FC(c);
        if (fc == CHANGE_STATE::CHANGE) {
          unsigned char fx = GET_CODE_WRITE_FX(c);
          unsigned char cx = GET_CODE_WRITE_CX(c);
          logD("DATA %d@%08x - FX %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), fx);
          // dataStream->writeBits(frequencyCodes.at(fx));
          AlphaCode mfc = controlCodeMergeMap.at(cx);
          dataStream->writeBits(mergedFrequencyCodes[mfc].at(fx));
        }
        CHANGE_STATE vc = GET_CODE_WRITE_VC(c);
        if (vc == CHANGE_STATE::CHANGE) {
          unsigned char vx = GET_CODE_WRITE_VX(c);
          logD("DATA %d@%08x - VX %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), vx);
          dataStream->writeBits(volumeCodes.at(vx));
        }
        // duration always 1
        // unsigned char duration = GET_CODE_WRITE_DURATION(c);
        // dataStream->writeBits(durationCodes.at(duration));
        break;
      }

      case CODE_TYPE::VOL_INC: {
        logD("DATA %d@%08x - VOL_INC", i, GET_ADDRESS_COMPONENTS(dataStream->position()));
        dataStream->writeBits(dataCommandCodes.at(CODE_VOL_INC));
        break;
      }

      case CODE_TYPE::VOL_DEC: {
        logD("DATA %d@%08x - VOL_DEC", i, GET_ADDRESS_COMPONENTS(dataStream->position()));
        dataStream->writeBits(dataCommandCodes.at(CODE_VOL_DEC));
        break;
      }

      case CODE_TYPE::PAUSE: {
        unsigned char duration = GET_CODE_WRITE_DURATION(c);
        logD("DATA %d@%08x - PAUSE %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), duration);
        dataStream->writeBits(dataCommandCodes.at(CODE_PAUSE_0));
        dataStream->writeBits(durationCodes.at(duration));
        break;
      }

      case CODE_TYPE::SUSTAIN: {
        unsigned char duration = GET_CODE_WRITE_DURATION(c);
        logD("DATA %d@%08x - SUSTAIN %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), duration);
        dataStream->writeBits(dataCommandCodes.at(CODE_SUSTAIN_0));
        dataStream->writeBits(durationCodes.at(duration));
        break;
      }

      case CODE_TYPE::VELOCITY: {
        unsigned char velocity = GET_CODE_VELOCITY(c);
        logD("DATA %d@%08x - VELOCITY %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), velocity);
        assert(dataCommandCodes.find(CODE_VELOCITY_0) != dataCommandCodes.end());
        assert(velocityCodes.find(velocity) != velocityCodes.end());
        dataStream->writeBits(dataCommandCodes.at(CODE_VELOCITY_0));
        dataStream->writeBits(velocityCodes.at(velocity));
        break;
      }

      case CODE_TYPE::BACK: {
        unsigned char vx = GET_CODE_WRITE_VX(c);
        logD("DATA %d@%08x - BACK VX %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), vx);
        dataStream->writeBits(dataCommandCodes.at(CODE_BACK_0));
        dataStream->writeBits(volumeCodes.at(vx));
        break;
      }

      case CODE_TYPE::JUMP: {

        JUMP_POINTER_TYPE jumpType = jumpTypeAssignments[i];
        switch (jumpType) {

          case JUMP_POINTER_TYPE::INDEX: {
            size_t index = jumpMap.at(c);
            logD("DATA %d@%08x - JUMP INDEX %d", i, GET_ADDRESS_COMPONENTS(dataStream->position()), index);
            dataStream->writeBits(jumpTypeCodes.at(JUMP_POINTER_TYPE::INDEX));
            dataStream->writeBits(index, addressIndexBits);
            break;
          }

          case JUMP_POINTER_TYPE::LONG: {
            size_t targetAddress = GET_CODE_JUMP_INDEX(c);
            logD("DATA %d@%08x - JUMP LONG %08x", i, GET_ADDRESS_COMPONENTS(dataStream->position()), targetAddress);
            dataStream->writeBits(jumpTypeCodes.at(JUMP_POINTER_TYPE::LONG));
            jumpRevisionMap[dataStream->position()] = std::pair<size_t, size_t>(i, targetAddress);
            dataStream->writeBits(targetAddress, addressBits);
            break;
          }

          case JUMP_POINTER_TYPE::SHORT: {
            size_t targetIndex = GET_CODE_JUMP_INDEX(c);
            logD("DATA %d@%08x - JUMP SHORT %08x", i, GET_ADDRESS_COMPONENTS(dataStream->position()), targetIndex);
            dataStream->writeBits(jumpTypeCodes.at(JUMP_POINTER_TYPE::SHORT));
            jumpRevisionMap[dataStream->position()] = std::pair<size_t, size_t>(i, targetIndex);
            dataStream->writeBits(targetIndex, 11);
            break;
          }

        } 
        break;
      }

      default:
        logD("bad code %08x", c);
        assert(false);
    }

  }

  for (auto& x : jumpRevisionMap) {
    dataStream->seek(x.first);
    JUMP_POINTER_TYPE jumpType = jumpTypeAssignments[x.second.first];
    size_t targetAddress = BITSTREAM_2_ADDRESS(positionMap[x.second.second]);
    switch (jumpType) {
      case JUMP_POINTER_TYPE::LONG: {
        dataStream->writeBits(targetAddress, addressBits);
        unsigned long bits = msb(targetAddress);
        logD("DATA - REMAP JUMP ADDRESS@%08x: %08x -> %08x (%08x is %d bits)", GET_ADDRESS_COMPONENTS(x.first), x.second.second, GET_ADDRESS_COMPONENTS(targetAddress), targetAddress, bits);
        break;
      }

      case JUMP_POINTER_TYPE::SHORT: {
        size_t targetAddressBytes = targetAddress >> 3;
        size_t sourceAddress = BITSTREAM_2_ADDRESS(x.first + 11 + streamDataOffset);
        size_t sourceAddressBytes = sourceAddress >> 3;
        size_t shiftAddr = targetAddress & 0x07;
        long distanceBytes = targetAddressBytes - sourceAddressBytes;
        if (distanceBytes > 127 || distanceBytes < -128) {
          tooBigJumps.push_back(x.second.first);
        }
        size_t shortJump = ((0xff & distanceBytes) << 3) | shiftAddr;
        dataStream->writeBits(shortJump, 11);
        logD("DATA - REMAP JUMP RELATIVE@%08x: %08x -> %08x -> %08x (%08x is %d bits) (distance %d is %d bits)", GET_ADDRESS_COMPONENTS(x.first), GET_ADDRESS_COMPONENTS(sourceAddress), shortJump, GET_ADDRESS_COMPONENTS(targetAddress), targetAddress, msb(targetAddress), distanceBytes, msb(distanceBytes));

        break;

      }

      default:
        assert(false);
    }

  }

  return dataStream;
}

// the codebook tables (CODEBOOK_FIRST_VALUES, CODEBOOK_LENGTHS, CODEBOOK_CODES) written to w; returns their bytes.
// writeBitstreams writes them and totalBytes counts them, both through here. counting (totalBytes, which the search
// calls for every candidate) skips the debug log
size_t DivExportTIAZip::writeCodebookTables(SafeWriter *w, bool counting) {
  size_t total = 0;
  w->writeText(fmt::sprintf("\nCODEBOOK_FIRST_VALUES"));
  total += writeCodebookFirstValues(
    w, 
    "audio_decode_command",
    dataCommandCodebook,
    dataCommandCodes
  );
  total += writeCodebookFirstValues(
    w,
    "audio_decode_span",
    trackCommandCodebook,
    trackCommandCodes
  );
  // total += writeCodebookFirstValues(w, "audio_decode_control", controlCodebook, controlCodes);
  for (auto &x : mergedControlCodebooks) {
    if (!counting) logD("writing first values for %d", x.first);
    total += writeCodebookFirstValues(
      w,
      fmt::sprintf("audio_decode_control_%d", x.first).c_str(),
      x.second,
      mergedControlCodes[x.first]
    );
  }
  // total += writeCodebookFirstValues(w, "audio_decode_frequency", frequencyCodebook, frequencyCodeIndex);
  for (auto &x : mergedFrequencyCodebooks) {
    if (!counting) logD("writing first values for %d", x.first);
    // KLUDGE: tryna block low weight low value business
    if (compressionLevel > 2 && x.first == 0) {
      if (!counting) logD("short circuit compression level 3+");
      w->writeText("\naudio_decode_control_0_frequency_FIRST_VALUES = 0");
      continue;
    }
    total += writeCodebookFirstValues(
      w,
      fmt::sprintf("audio_decode_control_%d_frequency", x.first).c_str(),
      x.second,
      mergedFrequencyCodes[x.first]
    );
  }
  total += writeCodebookFirstValues(w, "audio_decode_volume", volumeCodebook, volumeCodes);
  total += writeCodebookFirstValues(w, "audio_decode_duration", durationCodebook, durationCodes);
  total += writeCodebookFirstValues(w, "audio_decode_velocity", velocityCodebook, velocityCodes);
  total += writeCodebookFirstValues(w, "audio_decode_jump", jumpTypeCodebook, jumpTypeCodes);

  // BUGBUG: disable
  // // write control and decoder tables
  // w->writeText(fmt::sprintf("\nCODEBOOK_LAST_VALUES"));
  // total += writeCodebookLastValues(
  //   w, 
  //   "audio_decode_command",
  //   dataCommandCodebook,
  //   dataCommandCodes
  // );
  // total += writeCodebookLastValues(
  //   w,
  //   "audio_decode_span",
  //   trackCommandCodebook,
  //   trackCommandCodes
  // );
  // total += writeCodebookLastValues(w, "audio_decode_control", controlCodebook, controlCodes);
  // // total += writeCodebookLastValues(w, "audio_decode_frequency", frequencyCodebook, frequencyCodeIndex);
  // for (auto &x : mergedFrequencyCodebooks) {
  //   total += writeCodebookLastValues(
  //     w,
  //     fmt::sprintf("audio_decode_control_%d_frequency", x.first).c_str(),
  //     x.second,
  //     mergedFrequencyCodes[x.first]
  //   );
  // }
  // total += writeCodebookLastValues(w, "audio_decode_volume", volumeCodebook, volumeCodes);
  // total += writeCodebookLastValues(w, "audio_decode_duration", durationCodebook, durationCodes);
  // total += writeCodebookLastValues(w, "audio_decode_velocity", velocityCodebook, velocityCodes);


  // write length tables
  w->writeText(fmt::sprintf("\nCODEBOOK_LENGTHS"));
  size_t codebookTotal = 0;
  total += writeCodebookLengths(
    w, 
    "audio_decode_command",
    dataCommandCodebook,
    codebookTotal
  );
  total += writeCodebookLengths(
    w,
    "audio_decode_span",
    trackCommandCodebook,
    codebookTotal
  );
  //total += writeCodebookLengths(w, "audio_decode_control", controlCodebook, codebookTotal);
  for (auto &x : mergedControlCodebooks) {
    total += writeCodebookLengths(
      w,
      fmt::sprintf("audio_decode_control_%d", x.first).c_str(),
      x.second,
      codebookTotal
    );
  }
  for (auto &x : mergedFrequencyCodebooks) {
    // KLUDGE: tryna block low weight low value business
    if (compressionLevel > 2 && x.first == 0) {
      continue;
    }
    total += writeCodebookLengths(
      w,
      fmt::sprintf("audio_decode_control_%d_frequency", x.first).c_str(),
      x.second,
      codebookTotal
    );
  }
  total += writeCodebookLengths(w, "audio_decode_volume", volumeCodebook, codebookTotal);
  total += writeCodebookLengths(w, "audio_decode_duration", durationCodebook, codebookTotal);
  total += writeCodebookLengths(w, "audio_decode_velocity", velocityCodebook, codebookTotal);
  total += writeCodebookLengths(w, "audio_decode_jump", jumpTypeCodebook, codebookTotal);

  // codes
  w->writeText(fmt::sprintf("\nCODEBOOK_CODES"));
  total += writeCommandCodes(
    w,
    "audio_decode_command",
    dataCommandCodebook, 
    dataCommandCodes
  );
  total += writeCommandCodes(
    w,
    "audio_decode_span",
    trackCommandCodebook,
    trackCommandCodes
  );
  // total += writeDataCodes(w, "audio_decode_control", controlCodebook, controlCodes);
  for (auto &x : mergedControlCodebooks) {
    total += writeDataCodes(
      w,
      fmt::sprintf("audio_decode_control_%d", x.first).c_str(),
      x.second,
      mergedControlCodes[x.first]
    );
  }
  // total += writeDataCodes(w, "audio_decode_frequency", frequencyCodebook, frequencyCodeIndex);
  for (auto &x : mergedFrequencyCodebooks) {
    // KLUDGE: tryna block low weight low value business
    if (compressionLevel > 2 && x.first == 0) {
      continue;
    }
    total += writeDataCodes(
      w,
      fmt::sprintf("audio_decode_control_%d_frequency", x.first).c_str(),
      x.second,
      mergedFrequencyCodes[x.first]
    );
  }
  total += writeDataCodes(w, "audio_decode_volume", volumeCodebook, volumeCodes);
  total += writeDataCodes(w, "audio_decode_duration", durationCodebook, durationCodes);
  total += writeDataCodes(w, "audio_decode_velocity", velocityCodebook, velocityCodes);
  total += writeJumpCodes(w, "audio_decode_jump", jumpTypeCodebook, jumpTypeCodes);
  return total;
}

void DivExportTIAZip::writeBitstreams() {

  // the search scores by totalBytes: it must count what is written here
  size_t expectedBytes = totalBytes();
  // the player's table decode, run on every symbol of every codebook (computeHuffmanCycles): an export the player
  // would decode wrong fails, whether or not cycle weights are given
  size_t undecoded = computeHuffmanCycles();
  if (undecoded > 0) {
    logE("tiazip: the player would not decode %d symbols of the code tables", undecoded);
    failed = true;
  }
  size_t totalCompressedBytes = 0;

  size_t numSongs = e->song.subsong.size();

  // write track audio data
  SafeWriter* trackData = new SafeWriter;
  trackData->init();
  trackData->writeText("; Furnace Tracker audio data file\n");
  trackData->writeText("; TIAZip data format\n");
  trackData->writeText(fmt::sprintf("; Song: %s\n", e->song.name));
  trackData->writeText(fmt::sprintf("; Author: %s\n", e->song.author));

  trackData->writeText(fmt::sprintf("\nAUDIO_NUM_TRACKS = %d\n", numSongs));
  // the player reads index jump pointers of this many bits (cores: AUDIO_JUMP_INDEX_BITS, default 5)
  trackData->writeText(fmt::sprintf("AUDIO_JUMP_INDEX_BITS = %d\n", addressIndexBits));

  if (backCommand) {
    trackData->writeText("\n#include \"cores/tiazip_2b_player_core.asm\"\n");
  } else if (branchPointerOptimization) {
    trackData->writeText("\n#include \"cores/tiazip_2_player_core.asm\"\n");
  } else {
    trackData->writeText("\n#include \"cores/tiazip_1_player_core.asm\"\n");
  }

  // create a lookup table for use in player apps
  size_t songDataSize = 0;
  // one track table for all channels
  trackData->writeText("    MAC AUDIO_CONTROL_TABLE\n");
  trackData->writeText("AUDIO_TRACKS:\n");
  for (size_t subsong = 0; subsong < numSongs; subsong++) {
    // note reverse order for copy routine
    trackData->writeText(fmt::sprintf("    byte >(AUDIO_TRACK_S%d_C1_START - 1), <(AUDIO_TRACK_S%d_C1_START - 1)\n", subsong, subsong));
    trackData->writeText(fmt::sprintf("    byte >(AUDIO_TRACK_S%d_C0_START - 1), <(AUDIO_TRACK_S%d_C0_START - 1)\n", subsong, subsong));
    trackData->writeText(fmt::sprintf("    byte >(AUDIO_DATA_S%d_C1_START - 1)), <(AUDIO_DATA_S%d_C1_START - 1)\n", subsong, subsong));
    trackData->writeText(fmt::sprintf("    byte >(AUDIO_DATA_S%d_C0_START - 1)), <(AUDIO_DATA_S%d_C0_START - 1)\n", subsong, subsong));
    songDataSize += 8;
  }
  trackData->writeText("    ENDM\n");

  // write the data streams
  trackData->writeText("\nAUDIO_DATA_OFFSET");
  for (size_t subsong = 0; subsong < numSongs; subsong++) {
    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel += 1) {
      trackData->writeText(fmt::sprintf("\nAUDIO_DATA_S%d_C%d_START", subsong, channel));
      Bitstream *dataStream = dataStreams[subsong * NUM_ZIP_CHANNELS + channel];
      dataStream->seek(0);
      size_t mod = 0;
      size_t bytesWritten = 0;
      while (dataStream->hasBits()) {
        unsigned char uc = dataStream->readByte();
        if (mod == 0) {
          trackData->writeText(fmt::sprintf("\n    byte $%02x", uc));
        } else {
          trackData->writeText(fmt::sprintf(", $%02x", uc));
        }
        mod = (mod + 1) % 16;
        bytesWritten++;
      }
      trackData->writeText(fmt::sprintf("\n; AUDIO_DATA_S%d_C%d bytes: %d\n", subsong, channel, bytesWritten));
      totalCompressedBytes += bytesWritten;
      delete dataStream;
    }
  }

  // write the track streams
  for (size_t subsong = 0; subsong < numSongs; subsong++) {
    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel += 1) {
      trackData->writeText(fmt::sprintf("\nAUDIO_TRACK_S%d_C%d_START", subsong, channel));
      Bitstream *trackStream = trackStreams[subsong * NUM_ZIP_CHANNELS + channel];
      trackStream->seek(0);
      size_t mod = 0;
      size_t bytesWritten = 0;
      while (trackStream->hasBits()) {
        unsigned char uc = trackStream->readByte();
        if (mod == 0) {
          trackData->writeText(fmt::sprintf("\n    byte $%02x", uc));
        } else {
          trackData->writeText(fmt::sprintf(", $%02x", uc));
        }
        mod = (mod + 1) % 16;
        bytesWritten++;
      }
      trackData->writeText(fmt::sprintf("\n; AUDIO_TRACK_S%d_C%d bytes: %d\n", subsong, channel, bytesWritten));
      totalCompressedBytes += bytesWritten;
      delete trackStream;
    }
  }

  // write the jump table
  // 0hhhhlll lllllsss stored as 0ssshhhh llllllll
  trackData->writeText(fmt::sprintf("\nAUDIO_JUMP_TABLE_LO_START"));
  for (auto addr : jumpTableAddresses) {
      trackData->writeText(fmt::sprintf("\n    byte $%02x ; <%02x", (addr >> 3) & 0xff, addr));
      totalCompressedBytes += 1;
  }
  trackData->writeText(fmt::sprintf("\nAUDIO_JUMP_TABLE_HI_START"));
  for (auto addr : jumpTableAddresses) {
      trackData->writeText(fmt::sprintf("\n    byte $%02x ; >%02x", ((addr & 0x07) << 4) | ((addr >> 11) & 0x0f), addr));
      totalCompressedBytes += 1;
  }

  // write control and decoder tables
  totalCompressedBytes += writeCodebookTables(trackData, false);

  // macros
  writeCodebookMacro(
    trackData, 
    "audio_decode_command",
    "audio_data_stream_idx", 
    dataCommandCodebook
  );
  if (trackCommandCodebook.size() == 1) {
    // BUGBUG: massive kludge
    trackData->writeText("\n    ; audio_decode_span\n");
    trackData->writeText("    MAC audio_decode_span_MACRO\n");
    trackData->writeText("    lda #<CODE_STOP\n");
    trackData->writeText("    ENDM\n\n");
  } else {
    writeCodebookMacro(
      trackData,
      "audio_decode_span",
      "audio_span_stream_idx",
      trackCommandCodebook);
  }
  if (mergedControlCodebooks.size() == 1) {
    auto it = mergedControlCodebooks.begin();
    AlphaCode instrumentCode = (*it).first;
    trackData->writeText(fmt::sprintf("\naudio_decode_control_FIRST_VALUES = audio_decode_control_%d_FIRST_VALUES", instrumentCode));
    writeCodebookMacro(trackData, "audio_decode_control", "audio_data_stream_idx", controlCodebook);
  } else {
    trackData->writeText("\nCONTROL_TABLE");
    for (auto &x : mergedControlCodebooks) {
      AlphaCode instrumentCode = x.first;
      trackData->writeText(fmt::sprintf("\n    byte audio_decode_control_%d_FIRST_VALUES", instrumentCode));
    }
    trackData->writeText("\n    MAC audio_decode_control_MACRO\n");
    trackData->writeText("    txa\n");
    trackData->writeText("    lsr\n");
    trackData->writeText("    tay\n");
    //trackData->writeText("    ldx audio_data_stream_idx\n");
    trackData->writeText("    lda CONTROL_TABLE,y\n");
    trackData->writeText("    tay\n");
    trackData->writeText("    jsr audio_stream_read_symbol\n");
    trackData->writeText("    ENDM\n\n");
  }
  if (mergedFrequencyCodebooks.size() == 1) {
    auto it = mergedFrequencyCodebooks.begin();
    AlphaCode instrumentCode = (*it).first;
    trackData->writeText(fmt::sprintf("\naudio_decode_frequency_FIRST_VALUES = audio_decode_control_%d_frequency_FIRST_VALUES", instrumentCode));
    writeCodebookMacro(
      trackData,
      "audio_decode_frequency",
      "audio_data_stream_idx", 
      (*it).second
    );
  } else {
    trackData->writeText("\nCONTROL_FREQUENCY_TABLE");
    for (AlphaCode i = 0; i < 16; i++) {
      AlphaCode instrumentCode = controlCodeMergeMap.at(i);
      if (mergedFrequencyCodebooks.find(instrumentCode) == mergedFrequencyCodebooks.end()) {
        instrumentCode = 0;
      }
      trackData->writeText(fmt::sprintf("\n    byte audio_decode_control_%d_frequency_FIRST_VALUES", instrumentCode));
    }
    trackData->writeText("\n    MAC audio_decode_frequency_MACRO\n");
    trackData->writeText("    ldy audio_channel_cx,x\n");
    //trackData->writeText("    ldx audio_data_stream_idx\n");
    trackData->writeText("    lda CONTROL_FREQUENCY_TABLE,y\n");
    if (compressionLevel > 2) {
      trackData->writeText("    beq ._audio_decode_frequency_literal\n");
    }
    trackData->writeText("    tay\n");
    trackData->writeText("    jsr audio_stream_read_symbol\n");
    if (compressionLevel > 2) {
      trackData->writeText("    bpl ._audio_decode_frequency_save_fx ; always true\n");
      trackData->writeText("._audio_decode_frequency_literal\n");
      trackData->writeText("    lda audio_stream_buf,x\n");
      trackData->writeText("    ldy #%11110000\n");
      trackData->writeText("    jsr read_symbol_y\n");
      trackData->writeText("    sta audio_stream_buf,x\n");
      trackData->writeText("    tya\n");
      trackData->writeText("._audio_decode_frequency_save_fx\n");
    }
    trackData->writeText("    ENDM\n\n");
  }
  writeCodebookMacro(trackData, "audio_decode_volume", "audio_data_stream_idx", volumeCodebook);
  writeCodebookMacro(trackData, "audio_decode_duration", "audio_data_stream_idx", durationCodebook);
  writeCodebookMacro(trackData, "audio_decode_velocity", "audio_data_stream_idx", velocityCodebook);

  trackData->writeText(fmt::sprintf("\n\n; Song data size: %d\n", songDataSize));

  size_t totalCompressedCodeSequenceSize = 0;
  for (auto &x : compressedCodeSequences) {
    totalCompressedCodeSequenceSize += x.size();
  }
  size_t totalTrackSequenceSize = 0;
  for (auto &x : trackSequences) {
    totalTrackSequenceSize += x.size();
  }

  trackData->writeText(fmt::sprintf("; Compressed Code Sequence Length: %d\n", totalCompressedCodeSequenceSize));
  trackData->writeText(fmt::sprintf("; Track Sequence Length: %d\n", totalTrackSequenceSize));
  trackData->writeText(fmt::sprintf("; Compressed Bytes %d\n", totalCompressedBytes));
  if (totalCompressedBytes != expectedBytes) {
    logE("tiazip: %d bytes written, but totalBytes counts %d", totalCompressedBytes, expectedBytes);
  }

  output.push_back(DivROMExportOutput("Track_data.asm", trackData));

}

void DivExportTIAZip::validateBitstreams() {

  // validate bitstream
  size_t streamDataOffset = (baseDataOffset << 3);
  computeHuffmanCycles();
  codeBoundaryOps.assign(e->song.subsong.size() * NUM_ZIP_CHANNELS, std::vector<DecodeOps>());
  codeOwnOps.assign(e->song.subsong.size() * NUM_ZIP_CHANNELS, std::vector<DecodeOps>());
  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    for (int channel = 0; channel < NUM_ZIP_CHANNELS; channel += 1) {
      logD("starting validation %d %d", subsong, channel);
      // search: the codes as played (a stored code may stand in for one that leaves the same registers)
      auto &codeSequence = search ? playedSequences[subsong * NUM_ZIP_CHANNELS + channel] : codeSequences[subsong * NUM_ZIP_CHANNELS + channel];
      auto dataStream = dataStreams[subsong * NUM_ZIP_CHANNELS + channel];
      dataStream->seek(0);
      auto trackStream = trackStreams[subsong * NUM_ZIP_CHANNELS + channel];
      trackStream->seek(0);
      logD("reset streams %d %d", dataStream->position(), trackStream->position());
      size_t i = 0;
      size_t returnAddress = 0;
      size_t maxAddress = 0;
      unsigned char lastCx = 0;
      // back: the player's notes. Every write of control or frequency first copies the current note to the
      // previous one; BACK swaps them. lastCx is the current control (it picks the frequency table).
      unsigned char lastFx = 0, prevCx = 0, prevFx = 0;
      AlphaCode lastCommand = 0;
      // decode-time model: count what the player does, as it does it. cur holds the operations since the last
      // code; beforeCommand those before the command that is being decoded.
      auto &boundaryOps = codeBoundaryOps[subsong * NUM_ZIP_CHANNELS + channel];
      auto &ownOps = codeOwnOps[subsong * NUM_ZIP_CHANNELS + channel];
      DecodeOps cur, beforeCommand;
      // the player saves a return point before the jump pointer, and skips the pointer when it returns there
      size_t returnPointer = 0, maxPointer = 0;
      // the player moves its furthest return point when (address, bit buffer) of the saved point, compared as one
      // 24-bit number, is at least that of the furthest one. Within one byte that order is not the stream order
      // (the buffer shrinks as bits are read), so it can differ from maxAddress: count its moves as it does.
      uint32_t playerFF = 0;
      size_t playerFFPointer = 0;
      auto playerMark = [&](size_t p) -> uint32_t {
        if (p == 0) return 0;
        size_t byteIndex = (p - 1) >> 3;
        int consumed = ((p - 1) & 7) + 1;
        size_t keep = dataStream->position();
        dataStream->seek(byteIndex << 3);
        unsigned int b = dataStream->readByte();
        dataStream->seek(keep);
        unsigned int buf = consumed == 8 ? 1 : ((b >> consumed) | (1 << (8 - consumed)));
        return (uint32_t)((((streamDataOffset >> 3) + byteIndex) << 8) | buf);
      };
      auto playerSave = [&](size_t p) {
        uint32_t mark = playerMark(p);
        if (mark >= playerFF) {
          playerFF = mark;
          playerFFPointer = p;
          cur.n[OP_FFUP]++;
        }
      };
      auto loads = [](size_t p0, size_t p1) {
        // the player loads a stream byte when it reads the bit at a byte boundary
        int n = 0;
        for (size_t p = p0; p < p1; p++) {
          if ((p & 7) == 0) n++;
        }
        return n;
      };
      auto huff = [&](HuffmanTree *tree, Bitstream *stream) {
        size_t p0 = stream->position();
        AlphaCode c = tree->decode(stream);
        size_t p1 = stream->position();
        if (p1 > p0) {
          cur.n[OP_HSYM]++;
          cur.n[OP_HBIT] += p1 - p0;
          cur.n[OP_HLOAD] += loads(p0, p1);
          auto it = huffmanCycles.find(tree);
          if (it != huffmanCycles.end() && it->second.count(c)) {
            cur.n[OP_HCYC] += it->second.at(c);
          }
        }
        return c;
      };
      auto fixedBits = [&](Bitstream *stream, unsigned char bits) {
        size_t p0 = stream->position();
        size_t value = stream->readBits(bits);
        cur.n[OP_FBIT] += bits;
        cur.n[OP_FLOAD] += loads(p0, p0 + bits);
        return value;
      };
      auto frequency = [&](AlphaCode mfc) {
        HuffmanTree *tree = mergedFrequencyTrees.at(mfc);
        if (compressionLevel > 2 && mfc == 0 && mergedFrequencyCodebooks.size() > 1) {
          // the player reads frequencies of merged control 0 as 5 literal bits
          size_t p0 = dataStream->position();
          AlphaCode fx = tree->decode(dataStream);
          size_t p1 = dataStream->position();
          cur.n[OP_FREQLIT]++;
          cur.n[OP_FBIT] += p1 - p0;
          cur.n[OP_FLOAD] += loads(p0, p1);
          return fx;
        }
        return huff(tree, dataStream);
      };
      // a jump pointer: its type, then its bits; returns the type
      auto pointer = [&](Bitstream *stream, size_t &value, bool take) {
        JUMP_POINTER_TYPE type = (JUMP_POINTER_TYPE) huff(jumpTypeCodeTree, stream);
        switch (type) {
          case JUMP_POINTER_TYPE::LONG:
            value = fixedBits(stream, addressBits);
            cur.n[take ? OP_TAKE_LONG : OP_SKIP_LONG]++;
            break;
          case JUMP_POINTER_TYPE::SHORT:
            value = fixedBits(stream, 11);
            cur.n[take ? OP_TAKE_SHORT : OP_SKIP_SHORT]++;
            break;
          case JUMP_POINTER_TYPE::INDEX:
            value = fixedBits(stream, addressIndexBits);
            cur.n[take ? OP_TAKE_INDEX : OP_SKIP_INDEX]++;
            break;
        }
        return type;
      };
      while (dataStream->hasBits()) {
        beforeCommand = cur;
        size_t streamPosition = dataStream->position();
        logD("AT datastream=%08x trackstream=%08x", GET_ADDRESS_COMPONENTS(streamPosition), GET_ADDRESS_COMPONENTS(trackStream->position()));
        AlphaCode code;
        AlphaCode nextCommand = huff(dataCommandCodeTree, dataStream);
        if (lastCommand == CODE_BRANCH_POINT && nextCommand == CODE_BRANCH_POINT) {
          logD("SPAN: double branch point at %08x", streamPosition);
        }
        switch (nextCommand) {
          case CODE_WRITE_REGISTERS_111: {
            cur.n[OP_W111]++;
            if (backCommand) cur.n[OP_NOTESAVE]++;
            CHANGE_STATE cc = CHANGE_STATE::CHANGE;
            unsigned char cx = huff(mergedControlTrees.at(channel), dataStream);

            CHANGE_STATE fc = CHANGE_STATE::CHANGE;
            // unsigned char fx = frequencyTree->decode(dataStream);
            AlphaCode mfc = controlCodeMergeMap.at(cx);
            unsigned char fx = frequency(mfc);

            CHANGE_STATE vc = CHANGE_STATE::CHANGE;
            unsigned char vx = huff(volumeTree, dataStream);

            code = CODE_WRITE_REGISTERS(cc, cx, fc, fx, vc, vx, 1);
            prevCx = lastCx; prevFx = lastFx;
            lastCx = cx; lastFx = fx;
            break;
          }

          case CODE_WRITE_REGISTERS_110: {
            cur.n[OP_W110]++;
            if (backCommand) cur.n[OP_NOTESAVE]++;
            CHANGE_STATE cc = CHANGE_STATE::CHANGE;
            unsigned char cx = huff(mergedControlTrees.at(channel), dataStream);

            CHANGE_STATE fc = CHANGE_STATE::CHANGE;
            // unsigned char fx = frequencyTree->decode(dataStream);
            AlphaCode mfc = controlCodeMergeMap.at(cx);
            unsigned char fx = frequency(mfc);

            code = CODE_WRITE_REGISTERS(cc, cx, fc, fx, CHANGE_STATE::NOOP, 0, 1);
            prevCx = lastCx; prevFx = lastFx;
            lastCx = cx; lastFx = fx;
            break;
          }

          case CODE_WRITE_REGISTERS_101: {
            cur.n[OP_W101]++;
            if (backCommand) cur.n[OP_NOTESAVE]++;
            CHANGE_STATE cc = CHANGE_STATE::CHANGE;
            unsigned char cx = huff(mergedControlTrees.at(channel), dataStream);

            CHANGE_STATE vc = CHANGE_STATE::CHANGE;
            unsigned char vx = huff(volumeTree, dataStream);

            code = CODE_WRITE_REGISTERS(cc, cx, CHANGE_STATE::NOOP, 0, vc, vx, 1);
            prevCx = lastCx; prevFx = lastFx;
            lastCx = cx;
            break;
          }


          case CODE_WRITE_REGISTERS_100: {
            cur.n[OP_W100]++;
            if (backCommand) cur.n[OP_NOTESAVE]++;
            CHANGE_STATE cc = CHANGE_STATE::CHANGE;
            unsigned char cx = huff(mergedControlTrees.at(channel), dataStream);

            code = CODE_WRITE_REGISTERS(cc, cx, CHANGE_STATE::NOOP, 0, CHANGE_STATE::NOOP, 0, 1);
            prevCx = lastCx; prevFx = lastFx;
            lastCx = cx;
            break;
          }

          case CODE_WRITE_REGISTERS_011: {
            cur.n[OP_W011]++;
            if (backCommand) cur.n[OP_NOTESAVE]++;

            CHANGE_STATE fc = CHANGE_STATE::CHANGE;
            // unsigned char fx = frequencyTree->decode(dataStream);
            AlphaCode mfc = controlCodeMergeMap.at(lastCx);
            unsigned char fx = frequency(mfc);
            
            CHANGE_STATE vc = CHANGE_STATE::CHANGE;
            unsigned char vx = huff(volumeTree, dataStream);
  
            code = CODE_WRITE_REGISTERS(CHANGE_STATE::NOOP, lastCx, fc, fx, vc, vx, 1);
            prevCx = lastCx; prevFx = lastFx;
            lastFx = fx;
            break;
          }

          case CODE_WRITE_REGISTERS_001: {
            cur.n[OP_W001]++;

            CHANGE_STATE vc = CHANGE_STATE::CHANGE;
            unsigned char vx = huff(volumeTree, dataStream);

            code = CODE_WRITE_REGISTERS(CHANGE_STATE::NOOP, lastCx, CHANGE_STATE::NOOP, 0, vc, vx, 1);
            break;
          }

          case CODE_WRITE_REGISTERS_010: {
            cur.n[OP_W010]++;
            if (backCommand) cur.n[OP_NOTESAVE]++;

            CHANGE_STATE fc = CHANGE_STATE::CHANGE;
            // unsigned char fx = frequencyTree->decode(dataStream);
            AlphaCode mfc = controlCodeMergeMap.at(lastCx);
            unsigned char fx = frequency(mfc);

            code = CODE_WRITE_REGISTERS(CHANGE_STATE::NOOP, lastCx, fc, fx, CHANGE_STATE::NOOP, 0, 1);
            prevCx = lastCx; prevFx = lastFx;
            lastFx = fx;
            break;
          }

          case CODE_TAKE_DATA_JUMP: {
            // get address
            cur.n[OP_DJUMP]++;
            cur.n[OP_SAVE]++;
            size_t jumpPointer = dataStream->position();
            size_t nextAddress;
            size_t pointerValue;
            switch(pointer(dataStream, pointerValue, true)) {
              case JUMP_POINTER_TYPE::LONG:
                logD("DATA JUMP LONG"); {
                nextAddress = pointerValue;
                break;
              }

              case JUMP_POINTER_TYPE::SHORT: {
                logD("DATA JUMP SHORT from %08x", BITSTREAM_2_ADDRESS(dataStream->position()));
                // relative
                size_t relativeJump = pointerValue;
                size_t shiftAddr = relativeJump & 0x07;
                size_t relativeAddr = relativeJump >> 3;
                if (relativeAddr & 0x80) {
                  relativeAddr |= -256;
                }
                size_t nextAddressBytes = BITSTREAM_2_ADDRESS(dataStream->position()) >> 3;
                nextAddressBytes = nextAddressBytes + relativeAddr; 
                nextAddress = (nextAddressBytes << 3) | shiftAddr;
                logD("DATA JUMP SHORT next %08x nextBytes %08x offset %08x", nextAddress, nextAddressBytes, streamDataOffset);
                nextAddress += streamDataOffset;
                logD("DATA JUMP SHORT %08x =  rel|shift %08x|%08x to next %08x", relativeJump, relativeAddr, shiftAddr, nextAddress);
                break;
              }

              case JUMP_POINTER_TYPE::INDEX: {
                size_t index = pointerValue;
                nextAddress = jumpTableAddresses[index];
                logD("DATA JUMP INDEX %d -> %08x", index, nextAddress);
                break;
              }
            }
          
            cur.n[OP_SHIFT] += nextAddress & 7;
            nextAddress -= streamDataOffset;
            returnAddress = BITSTREAM_2_ADDRESS(dataStream->position());
            returnPointer = jumpPointer;
            if (maxAddress < returnAddress) {
              maxAddress = returnAddress;
              maxPointer = jumpPointer;
            }
            playerSave(jumpPointer);
            logD("seek X");
            dataStream->seek(ADDRESS_2_BITSTREAM(nextAddress));
            continue;
          }

          case CODE_BACK_0: {
            cur.n[OP_BACK]++;
            unsigned char vx = huff(volumeTree, dataStream);
            code = CODE_BACK(vx);
            std::swap(lastCx, prevCx);
            std::swap(lastFx, prevFx);
            break;
          }

          case CODE_VOL_INC: {
            code = CODE_VOL_INC;
            break;
          }


          case CODE_VOL_DEC: {
            code = CODE_VOL_DEC;
            break;
          }

          case CODE_PAUSE_0: {
            AlphaCode dx = huff(durationTree, dataStream);
            code = CODE_PAUSE((unsigned char) dx & 0x0f);
            break;
          }

          case CODE_SUSTAIN_0: {
            cur.n[OP_SUSTAIN]++;
            AlphaCode dx = huff(durationTree, dataStream);
            code = CODE_SUSTAIN((unsigned char) dx & 0x7f);
            break;
          }

          case CODE_VELOCITY_0: {
            AlphaCode dvx = huff(velocityTree, dataStream);
            code = CODE_VELOCITY((char) dvx);
            break;
          }

          case CODE_BRANCH_POINT: {
            logD("BRANCH - %08x", GET_ADDRESS_COMPONENTS(trackStream->position()));

            // jump and seek
            size_t trackPosition = trackStream->position();
            cur.n[OP_BRANCH]++;
            AlphaCode sx = huff(trackCommandTree, trackStream);
            size_t nextAddress;
            size_t pointerValue;
            size_t jumpPointer = dataStream->position();

            if (sx == CODE_STOP) {
              logD("STOP");
              cur.n[OP_STOP]++;
              code = CODE_STOP;
              break;

            } else if (sx == CODE_RETURN_LAST) {
              logD("seek A");
              assert(returnAddress < dataStream->size());
              // the player returns to the jump pointer and skips it
              cur.n[OP_SPAN_RLAST]++;
              dataStream->seek(returnPointer);
              pointer(dataStream, pointerValue, false);
              assert(dataStream->position() == ADDRESS_2_BITSTREAM(returnAddress));
              continue;

            } else if (sx == CODE_RETURN_FF) {
              logD("seek B");
              assert(maxAddress < dataStream->size());
              cur.n[OP_SPAN_RFF]++;
              if (playerFFPointer != maxPointer) {
                logW("tiazip: ss %d ch %d: the player's furthest return point (%d) is not the encoder's (%d)", subsong, channel, playerFFPointer, maxPointer);
              }
              dataStream->seek(maxPointer);
              pointer(dataStream, pointerValue, false);
              assert(dataStream->position() == ADDRESS_2_BITSTREAM(maxAddress));
              continue;
            
            } else if (sx == CODE_RETURN_NOOP) {
              assert(false);
              continue;
              
            } else if (sx == CODE_SKIP) {
              // skip next datastream address
              cur.n[OP_SPAN_SKIP]++;
              pointer(dataStream, pointerValue, false);
              continue;

            } else if (sx == CODE_TAKE_DATA_JUMP ) {
              cur.n[OP_SPAN_DJUMP]++;
              cur.n[OP_SAVE]++;
              switch(pointer(dataStream, pointerValue, true)) {

                case JUMP_POINTER_TYPE::LONG: {
                  logD("DATA JUMP LONG");
                  nextAddress = pointerValue;
                  break;
                }

                case JUMP_POINTER_TYPE::SHORT: {
                  logD("DATA JUMP SHORT from %08x", BITSTREAM_2_ADDRESS(dataStream->position()));
                  // relative
                  size_t relativeJump = pointerValue;
                  size_t shiftAddr = relativeJump & 0x07;
                  size_t relativeAddr = relativeJump >> 3;
                  if (relativeAddr & 0x80) {
                    relativeAddr |= -256;
                  }
                  size_t nextAddressBytes = BITSTREAM_2_ADDRESS(dataStream->position()) >> 3;
                  logD("DATA JUMP SHORT sourceAddr %d aka %08x nextBytes %d", dataStream->position(), BITSTREAM_2_ADDRESS(dataStream->position()), nextAddressBytes);
                  nextAddressBytes = nextAddressBytes + relativeAddr;
                  nextAddress = (nextAddressBytes << 3) | shiftAddr;
                  logD("DATA JUMP SHORT next %08x nextBytes %08x offset %08x", nextAddress, nextAddressBytes, streamDataOffset);
                  nextAddress += streamDataOffset;
                  logD("DATA JUMP SHORT %08x = %08x|%08x to %08x %d", relativeJump, relativeAddr, shiftAddr, nextAddress, nextAddressBytes);
                  break;
                }

                case JUMP_POINTER_TYPE::INDEX: {
                  size_t index = pointerValue;
                  nextAddress = jumpTableAddresses[index];
                  logD("DATA JUMP INDEX %d -> %08x", index, nextAddress);
                  break;
                }
              };

            } else if (sx == CODE_TAKE_TRACK_JUMP) {
              // now read track 
              cur.n[OP_SPAN_TJUMP]++;
              cur.n[OP_SAVE]++;
              switch(pointer(trackStream, pointerValue, true)) {

                case JUMP_POINTER_TYPE::LONG: {
                  logD("TRACK JUMP LONG");
                  nextAddress = pointerValue;
                  break;
                }

                case JUMP_POINTER_TYPE::SHORT: {
                  logD("TRACK JUMP SHORT from %08x", BITSTREAM_2_ADDRESS(dataStream->position()));
                  // relative
                  size_t relativeJump = pointerValue;
                  size_t shiftAddr = relativeJump & 0x07;
                  size_t relativeAddr = relativeJump >> 3;
                  if (relativeAddr & 0x80) {
                    relativeAddr |= -256;
                  }
                  size_t nextAddressBytes = BITSTREAM_2_ADDRESS(dataStream->position()) >> 3;
                  logD("TRACK JUMP SHORT sourceAddr %d aka %08x nextBytes %d", dataStream->position(), BITSTREAM_2_ADDRESS(dataStream->position()), nextAddressBytes);
                  nextAddressBytes = nextAddressBytes + relativeAddr;
                  nextAddress = (nextAddressBytes << 3) | shiftAddr;
                  logD("TRACK JUMP SHORT next %08x nextBytes %08x offset %08x", nextAddress, nextAddressBytes, streamDataOffset);
                  nextAddress += streamDataOffset;
                  logD("TRACK JUMP SHORT %08x = %08x|%08x to %08x %d", relativeJump, relativeAddr, shiftAddr, nextAddress, nextAddressBytes);
                  break;
                }

                case JUMP_POINTER_TYPE::INDEX: {
                  size_t index = pointerValue;
                  nextAddress = jumpTableAddresses[index];
                  logD("TRACK JUMP INDEX %d -> %08x", index, nextAddress);
                  break;
                }
              };

              // skip datastream pointer to get distance: the player does not, it skips the pointer when it returns
              {
                DecodeOps notRead = cur;
                pointer(dataStream, pointerValue, false);
                cur = notRead;
              }

            } else {
              // should not happen
              assert(false);
            }

            cur.n[OP_SHIFT] += nextAddress & 7;
            nextAddress -= streamDataOffset;
            returnAddress = BITSTREAM_2_ADDRESS(dataStream->position());
            returnPointer = jumpPointer;
            if (maxAddress < returnAddress) {
              maxAddress = returnAddress;
              maxPointer = jumpPointer;
            }
            playerSave(jumpPointer);
            logD("seek C");
            dataStream->seek(ADDRESS_2_BITSTREAM(nextAddress));
            continue;
          }
          
          default:
            assert(false);
        }
        AlphaCode codeToCompare = codeSequence[i++];
        if (searchSemantic && code != codeToCompare && GET_CODE_TYPE(code) == CODE_TYPE::WRITE_REGISTERS &&
            GET_CODE_TYPE(codeToCompare) == CODE_TYPE::WRITE_REGISTERS && !GET_CODE_WRITE_CC(code) && !GET_CODE_WRITE_CC(codeToCompare)) {
          // finding 3: a write with no control holds the control playing where it was stored, which can differ
          // here; the frequency it decodes is checked with the note below
          const AlphaCode cxField = (AlphaCode)0xff << 40;
          if ((code & ~cxField) == (codeToCompare & ~cxField)) codeToCompare = code;
        }
        if (code != codeToCompare) {
          logD("%d/%d: (%d/%d) [%d, %d] %016x ?= %016x", i, codeSequence.size(), streamPosition, dataStream->size(), returnAddress, maxAddress, code, codeToCompare);
        }
        assert(code == codeToCompare);
        {
          DecodeOps own = cur;
          own.sub(beforeCommand);
          boundaryOps.push_back(beforeCommand);
          ownOps.push_back(own);
          cur = DecodeOps();
        }
        // the decoded note (current control and frequency) must be the song's
        if (GET_CODE_TYPE(code) == CODE_TYPE::WRITE_REGISTERS || GET_CODE_TYPE(code) == CODE_TYPE::BACK) {
          unsigned short note = codeNotes[subsong * NUM_ZIP_CHANNELS + channel][i - 1];
          if (note != ((lastCx << 8) | lastFx)) {
            logE("note mismatch at %d: %04x != %02x%02x", i - 1, note, lastCx, lastFx);
          }
          assert(note == ((lastCx << 8) | lastFx));
        }
      }
      logD("ss %d ch %d is valid at %d/%d %d", subsong, channel, i, codeSequence.size(), dataStream->position());
      assert(i == codeSequence.size());
      assert(!dataStream->hasBits());
      assert(!trackStream->hasBits());

      streamDataOffset += (dataStream->bytesUsed() << 3);
    }
  }
}

void DivExportTIAZip::computeMergedFrequenciesDefault() {
  for (size_t i = 0; i < 16; i++) {
    controlCodeMergeMap[i] = 0;
  }
  if (compressionLevel == 4) {
    controlCodeMergeMap = {
      {0, 0},
      {1, 0},
      {2, 0},
      {3, 0},
      {4, 2},
      {5, 0},
      {6, 0},
      {7, 0},
      {8, 1},
      {9, 0},
      {10, 0},
      {11, 0},
      {12, 3},
      {13, 0},
      {14, 0},
      {15, 0}
    };
  } else if (compressionLevel == 3) {
    controlCodeMergeMap = {
      {0, 0},
      {1, 0},
      {2, 0},
      {3, 2},
      {4, 2},
      {5, 0},
      {6, 0},
      {7, 0},
      {8, 1},
      {9, 0},
      {10, 0},
      {11, 0},
      {12, 3},
      {13, 0},
      {14, 0},
      {15, 0}
    };
  } else if (compressionLevel == 2) {
    controlCodeMergeMap = {
      {0, 0},
      {1, 0},
      {2, 0},
      {3, 1},
      {4, 1},
      {5, 0},
      {6, 1},
      {7, 0},
      {8, 0},
      {9, 0},
      {10, 0},
      {11, 0},
      {12, 1},
      {13, 0},
      {14, 0},
      {15, 0}
    };
  }
  for (auto &x : initialFrequencyMap) {
    AlphaCode mergeFrequencyCode = controlCodeMergeMap[x.first];
    for (auto &f: x.second) {
      mergedFrequencyMap[mergeFrequencyCode][f.first] += f.second;
    }
    String row = "";
    for (size_t i = 0; i < 31; i++) {
      row += fmt::sprintf(" %02d", x.second[i]);
    }
    logD("F%02d %03d %s", x.first, mergeFrequencyCode, row);
  }
  for (auto &x : initialControlMap) {
    for (auto &f: x.second) {
      mergedControlMap[x.first][f.first] += f.second;
    }
    String row = "";
    for (size_t i = 0; i < 31; i++) {
      row += fmt::sprintf(" %02d", x.second[i]);
    }
    logD("C%02d %03d %s", x.first, x.first, row);
  }
  if (compressionLevel > 2) {
    size_t nodeLimit = 32; 
    for (size_t i = 0; i < nodeLimit; i++) {
      mergedFrequencyMap[0][i] = 1;
    }
  }
}

void DivExportTIAZip::computeMergedFrequenciesDynamic() {

  // weights
  std::map<AlphaCode, double> controlCodeWeights;
  std::priority_queue<std::pair<AlphaCode, size_t>, std::vector<std::pair<AlphaCode, size_t>>, CompareFrequencies> frequencyHeap;
  for (auto &x: initialFrequencyMap) {
    // compute total weight
    size_t weight = 0;
    for (auto &f: x.second) {
      weight += f.second;
    }

    logD("pushing frequency audcx %d weight %d", x.first, weight);
    controlCodeWeights[x.first] = weight;
    frequencyHeap.emplace(std::pair<AlphaCode, size_t>(x.first, weight));
  }

  String header = "       ";
  for (auto& c : controlCodeWeights) {
    header += fmt::sprintf("   F%02d", c.first);
  } 
  logD(header.c_str());

  // clusters
  String indent = "     ";
  for (auto ix = initialFrequencyMap.begin(); ix != initialFrequencyMap.end(); ix++) {
    auto& a = ix->second;
    String row = indent;
    double aTotalWeight = controlCodeWeights[ix->first];
    for (auto iy = ix; iy != initialFrequencyMap.end(); iy++) {
      auto& b = iy->second;
      double bTotalWeight = controlCodeWeights[iy->first];
      double chi = 0;
      for (auto& c : controlCodeWeights) {
        double weightA = ((double)a[c.first]) / aTotalWeight;
        double weightB = ((double)b[c.first]) / bTotalWeight;
        double weightC = weightA - weightB;
        chi += weightC * weightC;
      }
      row += fmt::sprintf(" %.3lf", chi);
    }
    logD("F%02d %s", ix->first, row);
    indent += "      ";
  }
  AlphaCode mergedFrequencyCode = 0;
  size_t totalWeight = 0;
  while (!frequencyHeap.empty()) {
    auto x = frequencyHeap.top();
    frequencyHeap.pop();
    const size_t nextWeight = x.second;
    if (compressionLevel > 1 && totalWeight > 0 && (totalWeight + nextWeight) > 100) {
      mergedFrequencyCode++;
      totalWeight = 0;
    }
    totalWeight += nextWeight;
    controlCodeMergeMap[x.first] = mergedFrequencyCode;
    logD("merged frequency tree %d audcx %d weight %d", mergedFrequencyCode, x.first, totalWeight);
  }
  for (auto &x : initialFrequencyMap) {
    AlphaCode mergeFrequencyCode = controlCodeMergeMap[x.first];
    for (auto &f: x.second) {
      mergedFrequencyMap[mergeFrequencyCode][f.first] += f.second;
    }
    String row = "";
    for (size_t i = 0; i < 31; i++) {
      row += fmt::sprintf(" %02d", x.second[i]);
    }
    logD("F%02d %03d %s", x.first, mergeFrequencyCode, row);
  }
}

size_t DivExportTIAZip::writeCodebookLengths(
  SafeWriter *w,
  const char *label,
  const std::vector<CodebookEntry> &codebook,
  size_t &total
) {
  size_t bytesWritten = 0;
  size_t currentLength = 0;
  w->writeText(fmt::sprintf("\n%s_LENGTHS = . - CODEBOOK_LENGTHS", label));
  for (auto &entry : codebook) {
    if (entry.height == 0) {
      continue;
    }
    if (currentLength == 0) {
      currentLength = entry.height - 1;
    }
    if (entry.height > currentLength) {
      currentLength += 1;
      // one guard for every length no code has (as writeCodebookFirstValues)
      while (entry.height > currentLength) {
        w->writeText("\n    byte $00");
        bytesWritten += 1;
        currentLength += 1;
      }
      w->writeText(fmt::sprintf("\n    byte %d", total));
      bytesWritten += 1;
    }
    total += 1;
  }
  if (currentLength > 0 && currentLength < 7) {
    w->writeText(fmt::sprintf("\n    byte %d", total));
    bytesWritten += 1;
  }
  return bytesWritten;
}

size_t DivExportTIAZip::writeCodebookFirstValues(
  SafeWriter *w,
  const char *label,
  const std::vector<CodebookEntry> &codebook,
  const std::map<AlphaCode, std::vector<bool>> &codeIndex
) {
  size_t bytesWritten = 0;
  size_t lastHeight = 0;
  w->writeText(fmt::sprintf("\n%s_FIRST_VALUES = . - CODEBOOK_FIRST_VALUES", label));
  for (auto &entry : codebook) {
    if (entry.height == lastHeight) {
      continue;
    }
    AlphaCode code = entry.code;
    String bitcode = "1";
    auto it = codeIndex.find(code);
    if (it != codeIndex.end()) {
      auto &bitvec = (*it).second;  
      for (int i = bitvec.size(); --i >= 0; ) {
        bitcode += bitvec.at(i) ? "1" : "0";
      }
    }
    if (lastHeight == 0) {
      lastHeight = entry.height - 1;
    } else if (lastHeight == entry.height) {
      continue;
    }
    lastHeight += 1;
    // a guard entry for every length no code has: the player's read_symbol steps one length per table entry, so
    // codes after a gap of two or more lengths (as 4 then 7) were read as the wrong symbol with a single guard
    while (lastHeight < entry.height) {
      w->writeText(fmt::sprintf("\n    byte %%%s; guard", bitcode.substr(0, lastHeight + 1)));
      bytesWritten += 1;
      lastHeight += 1;
    }
    w->writeText(fmt::sprintf("\n    byte %%%s", bitcode));
    bytesWritten += 1;
  }
  if (lastHeight > 0 && lastHeight < 7) {
    w->writeText("\n    byte $ff");
    bytesWritten += 1;
  }
  return bytesWritten;
}

size_t DivExportTIAZip::writeCodebookLastValues(
  SafeWriter *w,
  const char *label,
  const std::vector<CodebookEntry> &codebook,
  const std::map<AlphaCode, std::vector<bool>> &codeIndex
) {
  size_t bytesWritten = 0;
  w->writeText(fmt::sprintf("\n%s_LAST_VALUES = . - CODEBOOK_LAST_VALUES", label));
  for (size_t i = 0; i < codebook.size(); i++) {
    auto &entry = codebook[i];
    if ((i + 1) < codebook.size() && entry.height == codebook[i + 1].height) {
      continue;
    }
    if (entry.height > 0) {
      AlphaCode code = entry.code;
      String bitcode = "1";
      auto it = codeIndex.find(code);
      if (it != codeIndex.end()) {
        auto &bitvec = (*it).second;  
        for (int i = bitvec.size(); --i >= 0; ) {
          bitcode += bitvec.at(i) ? "1" : "0";
        }
      }
      w->writeText(fmt::sprintf("\n    byte <(%%%s + 1)", bitcode));
      bytesWritten += 1;
    }
  }
  return bytesWritten;
}

size_t DivExportTIAZip::writeCommandCodes(
  SafeWriter *w,
  const char *label,
  const std::vector<CodebookEntry> &codebook,
  const std::map<AlphaCode, std::vector<bool>> &codeIndex
) {
  size_t bytesWritten = 0;  
  w->writeText(fmt::sprintf("\n%s_CODES = . - CODEBOOK_CODES", label));
  for (auto &entry : codebook) {
    if (entry.height == 0) {
      continue;
    }
    AlphaCode code = entry.code;
    CODE_TYPE type = GET_CODE_TYPE(code);
    String bitcode = "";
    auto it = codeIndex.find(code);
    if (it != codeIndex.end()) {
      auto &bitvec = (*it).second;  
      for (int i = bitvec.size(); --i >= 0; ) {
        bitcode += bitvec.at(i) ? "1" : "0";
      }
    }
    if (code == CODE_BRANCH_POINT) {
      w->writeText(fmt::sprintf("\n    byte <CODE_BRANCH_POINT; %s", bitcode));
    } else if (code == CODE_TAKE_DATA_JUMP) {
      w->writeText(fmt::sprintf("\n    byte <CODE_TAKE_DATA_JUMP; %s", bitcode));
    } else if (code == CODE_TAKE_TRACK_JUMP) {
      w->writeText(fmt::sprintf("\n    byte <CODE_TAKE_TRACK_JUMP; %s", bitcode));
    } else if (code == CODE_STOP) {
      w->writeText(fmt::sprintf("\n    byte <CODE_STOP; %s", bitcode));
    } else if (code == CODE_RETURN_LAST) {
      w->writeText(fmt::sprintf("\n    byte <CODE_RETURN_LAST; %s", bitcode));
    } else if (code == CODE_RETURN_FF) {
      w->writeText(fmt::sprintf("\n    byte <CODE_RETURN_FF; %s", bitcode));        
    } else if (code == CODE_RETURN_NOOP) {
      w->writeText(fmt::sprintf("\n    byte <CODE_RETURN_NOOP; %s", bitcode));
    } else if (code == CODE_SKIP) {
      w->writeText(fmt::sprintf("\n    byte <CODE_SKIP; %s", bitcode));
    } else if (type == CODE_TYPE::JUMP) {
      w->writeText(fmt::sprintf("\n    byte <CODE_JUMP; %s", bitcode));
    } else if (type == CODE_TYPE::VOL_DEC) {
      w->writeText(fmt::sprintf("\n    byte <CODE_VOL_DEC; %s", bitcode));
    } else if (type == CODE_TYPE::VOL_INC) {
      w->writeText(fmt::sprintf("\n    byte <CODE_VOL_INC; %s", bitcode));
    } else if (type == CODE_TYPE::PAUSE) {
      w->writeText(fmt::sprintf("\n    byte <CODE_PAUSE; %s", bitcode));
    } else if (type == CODE_TYPE::SUSTAIN) {
      w->writeText(fmt::sprintf("\n    byte <CODE_SUSTAIN; %s", bitcode));
    } else if (type == CODE_TYPE::VELOCITY) {
      w->writeText(fmt::sprintf("\n    byte <CODE_VELOCITY; %s", bitcode));
    } else if (type == CODE_TYPE::BACK) {
      w->writeText(fmt::sprintf("\n    byte <CODE_BACK; %s", bitcode));
    } else if (type == CODE_TYPE::WRITE_REGISTERS) {
      if (code == CODE_WRITE_REGISTERS_001) {
        w->writeText(fmt::sprintf("\n    byte <CODE_WRITE_REGISTERS_001; %s", bitcode));
      } else if (code == CODE_WRITE_REGISTERS_010) {
        w->writeText(fmt::sprintf("\n    byte <CODE_WRITE_REGISTERS_010; %s", bitcode));
      } else if (code == CODE_WRITE_REGISTERS_011) {
        w->writeText(fmt::sprintf("\n    byte <CODE_WRITE_REGISTERS_011; %s", bitcode));
      } else if (code == CODE_WRITE_REGISTERS_100) {
        w->writeText(fmt::sprintf("\n    byte <CODE_WRITE_REGISTERS_100; %s", bitcode));
      } else if (code == CODE_WRITE_REGISTERS_101) {
        w->writeText(fmt::sprintf("\n    byte <CODE_WRITE_REGISTERS_101; %s", bitcode));
      } else if (code == CODE_WRITE_REGISTERS_110) {
        w->writeText(fmt::sprintf("\n    byte <CODE_WRITE_REGISTERS_110; %s", bitcode));
      } else if (code == CODE_WRITE_REGISTERS_111) {
        w->writeText(fmt::sprintf("\n    byte <CODE_WRITE_REGISTERS_111; %s", bitcode));
      } else {
        assert(false);
      }
    } else {
      assert(false);
    }
    bytesWritten +=1;
  }
  return bytesWritten;
}

size_t DivExportTIAZip::writeJumpCodes(
  SafeWriter *w,
  const char *label,
  const std::vector<CodebookEntry> &codebook,
  const std::map<AlphaCode, std::vector<bool>> &codeIndex
) {
  size_t bytesWritten = 0;  
  w->writeText(fmt::sprintf("\n%s_CODES = . - CODEBOOK_CODES", label));
  for (auto &entry : codebook) {
    if (entry.height == 0) {
      continue;
    }
    AlphaCode code = entry.code;
    CODE_TYPE type = GET_CODE_TYPE(code);
    String bitcode = "";
    auto it = codeIndex.find(code);
    if (it != codeIndex.end()) {
      auto &bitvec = (*it).second;  
      for (int i = bitvec.size(); --i >= 0; ) {
        bitcode += bitvec.at(i) ? "1" : "0";
      }
    }
    if (code == JUMP_POINTER_TYPE::LONG) {
      w->writeText(fmt::sprintf("\n    byte <CODE_JUMP_LONG; %s", bitcode));
    } else if (code == JUMP_POINTER_TYPE::SHORT) {
      w->writeText(fmt::sprintf("\n    byte <CODE_JUMP_SHORT; %s", bitcode));
    } else if (code == JUMP_POINTER_TYPE::INDEX) {
      w->writeText(fmt::sprintf("\n    byte <CODE_JUMP_INDEX; %s", bitcode));
    } else {
      assert(false);
    }
    bytesWritten +=1;
  }
  return bytesWritten;
}

size_t DivExportTIAZip::writeDataCodes(
  SafeWriter *w,
  const char *label,
  const std::vector<CodebookEntry> &codebook,
  const std::map<AlphaCode, std::vector<bool>> &codeIndex
) {
  size_t bytesWritten = 0;  
  w->writeText(fmt::sprintf("\n%s_CODES = . - CODEBOOK_CODES", label));
  for (auto &entry : codebook) {
    if (entry.height == 0) {
      continue;
    }
    AlphaCode code = entry.code;
    String bitcode = "";
    auto it = codeIndex.find(code);
    if (it != codeIndex.end()) {
      auto &bitvec = (*it).second;  
      for (int i = bitvec.size(); --i >= 0; ) {
        bitcode += bitvec.at(i) ? "1" : "0";
      }
    }
    assert(code < 256);
    w->writeText(fmt::sprintf("\n    byte %d ; %s", code, bitcode));
    bytesWritten +=1;
  }
  return bytesWritten;
}


void DivExportTIAZip::writeCodebookMacro(
  SafeWriter *w,
  const char *label,
  const char *track,
  const std::vector<CodebookEntry> &codebook
) {
  w->writeText(fmt::sprintf("\n    ; %s\n", label));
  w->writeText(fmt::sprintf("\n    MAC %s_MACRO\n", label));
  if (codebook.size() == 1) {
    AlphaCode code = codebook.at(0).code;
    w->writeText(fmt::sprintf("    lda #%d\n", code));

  } else {
    //w->writeText(fmt::sprintf("    ldx %s\n", track));
    w->writeText(fmt::sprintf("    ldy #%s_FIRST_VALUES\n", label));
    w->writeText("    jsr audio_stream_read_symbol\n");
  }
  w->writeText("\n    ENDM\n\n");
}

void DivExportTIAZip::validateCodeSequence(
  size_t subsong,
  int channel,
  const std::vector<AlphaCode> &codeSequence,
  const std::vector<AlphaCode> &compressedCodeSequence,
  const std::vector<AlphaCode> &trackSequence
) {
  // Test compression correctness 
  auto it = trackSequence.begin();
  size_t nextReadIndex = 0, compareIndex = 0;
  size_t maxIndex = 0;
  size_t returnIndex = 0;
  while (true) {
    AlphaCode c = compressedCodeSequence[nextReadIndex];
    CODE_TYPE codeType = GET_CODE_TYPE(c);
    if (c == CODE_TAKE_DATA_JUMP) {
        nextReadIndex++;
        AlphaCode c = compressedCodeSequence[nextReadIndex];
        size_t jumpIndex = GET_CODE_JUMP_INDEX(c);
        assert(CODE_TYPE::JUMP == GET_CODE_TYPE(c));
        if (jumpIndex >= maxIndex) {
          logD("missed force goto back to front");
        }
        if (jumpIndex == returnIndex) {
          logD("missed force goto back to last");
        }
        returnIndex = nextReadIndex + 1;
        if (returnIndex >= maxIndex) {
          maxIndex = returnIndex;
        }
        nextReadIndex = jumpIndex;
        continue;

    } else if (codeType == CODE_TYPE::BRANCH_POINT) {
      nextReadIndex++;
      assert(it != trackSequence.end());
      AlphaCode s = *it++;
      if (s == CODE_STOP) {
        AlphaCode x = codeSequence[compareIndex];
        if (x != CODE_STOP) {
          logD("%d %d | %d: no stop found at %d: %016x", subsong, channel, nextReadIndex, compareIndex, x);
          assert(false);
        }
        assert(it == trackSequence.end());
        compareIndex++;
        break;
        
      } else if (s == CODE_SKIP) {
        // skip 1 in data stream 
        nextReadIndex++;
        
      } else if (s == CODE_TAKE_DATA_JUMP) {
        AlphaCode c = compressedCodeSequence[nextReadIndex];
        size_t jumpIndex = GET_CODE_JUMP_INDEX(c);
        assert(CODE_TYPE::JUMP == GET_CODE_TYPE(c));
        if (jumpIndex >= maxIndex) {
          logD("missed goto back to front");
        }
        if (jumpIndex == returnIndex) {
          logD("missed goto back to last");
        }
        returnIndex = nextReadIndex + 1;
        if (returnIndex >= maxIndex) {
          maxIndex = returnIndex;
        }
        logD("goto %d", jumpIndex);
        nextReadIndex = jumpIndex;

      } else if (s == CODE_RETURN_FF) {
        logD("return to front %d", maxIndex);
        nextReadIndex = maxIndex;
        it++;

      } else if (s == CODE_RETURN_LAST) {
        logD("return to last %d", returnIndex);
        nextReadIndex = returnIndex;
        it++;

      } else if (s == CODE_TAKE_TRACK_JUMP) {
        s = *it++;
        size_t jumpIndex = GET_CODE_JUMP_INDEX(s);
        if (jumpIndex >= maxIndex) {
          logD("missed jump back to front");
        }
        if (jumpIndex == returnIndex) {
          logD("missed jump back to last");
        }
        returnIndex = nextReadIndex + 1;
        if (returnIndex >= maxIndex) {
          maxIndex = returnIndex;
        }
        logD("jump to %d", jumpIndex);
        nextReadIndex = jumpIndex;

      } else {
        assert(false);
      }
    } else {
      AlphaCode x = codeSequence[compareIndex];
      if (c != x) {
        logD("%d %d | %d: %08x    %08x",subsong, channel, nextReadIndex-1, compressedCodeSequence[nextReadIndex-1], codeSequence[compareIndex-1]);
        logD("%d %d | %d: %08x <> %08x (%d)",subsong, channel, nextReadIndex, c, x, compareIndex);
        logD("%d %d | %d: %08x    %08x",subsong, channel, nextReadIndex+1, compressedCodeSequence[nextReadIndex+1], codeSequence[compareIndex+1]);
        assert(false);
      }
      nextReadIndex++;
      compareIndex++;
    }
  }
    
  logD("valid at %d/%d", compareIndex, codeSequence.size());
  assert(compareIndex == codeSequence.size());
}

size_t DivExportTIAZip::encodeChannelStateCodes(
  const ChannelState& next,
  const char duration,
  const ChannelState& last,
  const int velocity,
  std::vector<AlphaCode> &out,
  bool canBack,
  unsigned char prevCx,
  unsigned char prevFx)
{
  // when duration is zero... some kind of rounding issue has happened upstream... we force to 1...
  if (duration == 0) {
      logD("0 duration note");
  }
  int framecount = duration > 0 ? duration : 1;

  unsigned char audcx = next.registers[0];
  unsigned char audfx = next.registers[1];
  unsigned char audvx = next.registers[2];
  //unsigned char predVx = CLAMP(last.registers[2] + velocity, 0, 15);
  CHANGE_STATE cc = audcx != last.registers[0] ? CHANGE_STATE::CHANGE : CHANGE_STATE::NOOP;
  CHANGE_STATE fc = audfx != last.registers[1] ? CHANGE_STATE::CHANGE : CHANGE_STATE::NOOP;
  CHANGE_STATE vc = audvx != last.registers[2] ? CHANGE_STATE::CHANGE : CHANGE_STATE::NOOP;
  //predVx != audvx ? CHANGE_STATE::CHANGE : CHANGE_STATE::NOOP;
  //char vxd = audvx - last.registers[2];
  // if (audvx == last.registers[2] + 1) {
  //   audvx = 0x10;
  // } else if (last.registers[2] == audvx + 1) {
  //   audvx = 0xf0;
  // }

  // BUGBUG: this is important, a sustain is likely to come after a node
  // maybe not a pause
  unsigned char dx = 1; // framecount > 2 ? 2 : framecount;

  // BUGBUG: this is also important, seldom make control changes by themselves
  if (changeControlPredict && cc > 0) {
    // fc = CHANGE_STATE::CHANGE;
    fc = vc = CHANGE_STATE::CHANGE;
  };
  if (changeFrequencyPredict && fc > 0) {
    vc = CHANGE_STATE::CHANGE;
  }

  size_t codesWritten = 0;
  // BUGBUG: PAUSE problematic 
  // if (audvx == 0) {
  //   assert(dx > 0);
  //   // BUGBUG: PAUSE CAN BE LONGER?
  //   out.emplace_back(CODE_PAUSE(dx - 1));
  //   codesWritten++;
  // } else 
  if (canBack && cc + fc > 0 && audcx == prevCx && audfx == prevFx) {
    // the note before the current one: BACK, always with a volume
    out.emplace_back(CODE_BACK(audvx));
    codesWritten++;
  } else if (cc + fc + vc> 0) {
    out.emplace_back(CODE_WRITE_REGISTERS(
      cc,
      audcx,
      fc,
      fc == CHANGE_STATE::NOOP ? 0 : audfx,
      vc,
      vc == CHANGE_STATE::NOOP ? 0 : audvx,
      dx
    ));
    codesWritten++;
  }
  //  else if (vc > 0) {
  //   if (vxd == -1) {
  //     out.emplace_back(CODE_VOL_DEC);
  //   } else if (vxd == 1) {
  //     out.emplace_back(CODE_VOL_INC);
  //   } else {
  //     out.emplace_back(CODE_WRITE_REGISTERS(cc, audcx, fc, 0, vc, audvx, dx));
  //   }
  //   codesWritten++;
  // }
  if (codesWritten > 0) {
    framecount = framecount - dx;
  }

  while (framecount > 0) {
    unsigned char dx = framecount > maxSustain ? maxSustain : framecount;
    framecount = framecount - dx;
    out.emplace_back(CODE_SUSTAIN(dx - 1));
    codesWritten++;
  } 

  return codesWritten;
}

void DivExportTIAZip::writeWaveformHeader(SafeWriter* w, const char * key) {
  w->writeText(fmt::sprintf("%s_ADDR\n", key));
}


// ---------------------------------------------------------------------------------------------------------------
// decode-time model (cycleWeights, cycleLimit, decodeOps)

static const char *DECODE_OP_NAMES[NUM_DECODE_OPS] = {
  "hsym", "hbit", "hload", "fbit", "fload",
  "w111", "w110", "w101", "w100", "w011", "w010", "w001",
  "back", "sustain", "branch", "djump", "stop",
  "span_skip", "span_djump", "span_tjump", "span_rlast", "span_rff",
  "take_long", "take_short", "take_index",
  "skip_long", "skip_short", "skip_index",
  "shift", "save", "ffup", "freqlit", "hcyc", "notesave"
};

// the weights file: one "name value" per line, # starts a comment. Names are the DECODE_OP_NAMES, the
// intercepts c1_dec, c1_idle, c0_dec, c0_idle (a channel that decodes a code, or only counts down its timer), gap
// (from channel 1's last write to channel 0's start), budget (the most cycles that keep a frame on time, both
// channels) and margin (the worst under-estimate seen in calibration)
bool DivExportTIAZip::readCycleWeights(const String &path) {
  FILE *f = fopen(path.c_str(), "r");
  if (f == NULL) {
    return false;
  }
  char line[512];
  while (fgets(line, sizeof(line), f) != NULL) {
    char name[128];
    double value;
    if (line[0] == '#') {
      continue;
    }
    if (sscanf(line, "%127s %lf", name, &value) == 2) {
      cycleWeights[name] = value;
    }
  }
  fclose(f);
  for (const char *needed : {"budget", "c1_dec", "c1_idle", "c0_dec", "c0_idle"}) {
    if (cycleWeights.find(needed) == cycleWeights.end()) {
      logE("tiazip: cycleWeights has no %s", needed);
      return false;
    }
  }
  return true;
}

double DivExportTIAZip::opCycles(const DecodeOps &ops) const {
  double cycles = 0;
  for (int i = 0; i < NUM_DECODE_OPS; i++) {
    if (ops.n[i] == 0) continue;
    auto it = cycleWeights.find(DECODE_OP_NAMES[i]);
    if (it != cycleWeights.end()) {
      cycles += it->second * ops.n[i];
    }
  }
  return cycles;
}

// per frame of a subsong, the code each channel decodes (-1: none, its timer runs). The last frame is the loop:
// channel 1 (decoded first) reads its way to STOP, the player restarts, then both channels decode code 0.
struct FrameCodes {
  long code[NUM_ZIP_CHANNELS];
};

static std::vector<FrameCodes> frameCodes(const std::vector<AlphaCode> *codeSequences, size_t &stopIndex1) {
  std::vector<FrameCodes> frames;
  size_t lengths[NUM_ZIP_CHANNELS];
  for (int channel = 0; channel < (int)NUM_ZIP_CHANNELS; channel++) {
    const std::vector<AlphaCode> &codes = codeSequences[channel];
    size_t frame = 0;
    for (size_t k = 0; k < codes.size(); k++) {
      AlphaCode c = codes[k];
      if (c == CODE_STOP) {
        if (channel == 1) stopIndex1 = k;
        break;
      }
      if (frames.size() <= frame) {
        FrameCodes fc;
        for (auto &x : fc.code) x = -1;
        frames.resize(frame + 1, fc);
      }
      frames[frame].code[channel] = k;
      frame += GET_CODE_TYPE(c) == CODE_TYPE::SUSTAIN ? GET_CODE_WRITE_DURATION(c) + 1 : 1;
    }
    lengths[channel] = frame;
  }
  if (lengths[0] != lengths[1]) {
    logW("tiazip: channels are %d and %d frames long", lengths[0], lengths[1]);
  }
  size_t n = lengths[0] > lengths[1] ? lengths[0] : lengths[1];
  FrameCodes fc;
  for (auto &x : fc.code) x = -1;
  frames.resize(n, fc);
  return frames;
}

// one channel's modelled cycles in a frame of a subsong (loop: the loop frame)
struct FrameCycles {
  double channel[NUM_ZIP_CHANNELS];
  double boundary[NUM_ZIP_CHANNELS]; // the part a protected code would save
  long protectCode[NUM_ZIP_CHANNELS]; // the leftmost code to protect for that, or -1
  double both;
};

size_t DivExportTIAZip::applyCycleLimit(String &report) {
  double budget = cycleWeights["budget"];
  double margin = cycleWeights.count("margin") ? cycleWeights["margin"] : 0;
  double gap = cycleWeights.count("gap") ? cycleWeights["gap"] : 0;
  size_t added = 0, over = 0, stuck = 0;
  double worst = 0;
  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    size_t base = subsong * NUM_ZIP_CHANNELS;
    size_t stop1 = 0;
    std::vector<FrameCodes> frames = frameCodes(&codeSequences[base], stop1);
    for (size_t f = 0; f <= frames.size(); f++) {
      bool loop = f == frames.size();
      FrameCycles fc;
      fc.both = gap;
      for (int channel = 0; channel < (int)NUM_ZIP_CHANNELS; channel++) {
        size_t si = base + channel;
        long k = loop ? 0 : frames[f].code[channel];
        const char *dec = channel ? "c1_dec" : "c0_dec";
        const char *idle = channel ? "c1_idle" : "c0_idle";
        fc.boundary[channel] = 0;
        fc.protectCode[channel] = -1;
        if (k < 0) {
          fc.channel[channel] = cycleWeights[idle];
        } else {
          fc.channel[channel] = cycleWeights[dec] + opCycles(codeBoundaryOps[si][k]) + opCycles(codeOwnOps[si][k]);
          if (k > 0) {
            fc.boundary[channel] = opCycles(codeBoundaryOps[si][k]);
            fc.protectCode[channel] = copyMaps[si][k - 1];
          }
        }
        if (loop && channel == 1) {
          // the way to STOP, from the last code
          fc.channel[channel] += opCycles(codeBoundaryOps[si][stop1]) + opCycles(codeOwnOps[si][stop1]);
          fc.boundary[channel] = opCycles(codeBoundaryOps[si][stop1]);
          fc.protectCode[channel] = stop1 > 0 ? (long)copyMaps[si][stop1 - 1] : -1;
        }
        fc.both += fc.channel[channel];
      }
      if (fc.both > worst) worst = fc.both;
      double excess = fc.both + margin - budget;
      if (excess <= 0) continue;
      over++;
      // a jump whose code is already protected (by an earlier frame of this round) is gone for free; of the
      // others, protect one that is enough on its own and breaks the fewest copies, or else both
      bool any = false;
      int fresh[2], nfresh = 0;
      for (int channel = 0; channel < 2; channel++) {
        long code = fc.protectCode[channel];
        if (code < 0 || fc.boundary[channel] <= 0) continue;
        if (protectedCodes[base + channel].count((size_t)code)) {
          excess -= fc.boundary[channel];
        } else {
          fresh[nfresh++] = channel;
        }
      }
      if (excess > 0 && nfresh > 0) {
        // copies that end on the code (each needs one more branch once it is protected)
        auto breaks = [&](int channel) {
          const std::vector<size_t> &cm = copyMaps[base + channel];
          size_t code = (size_t)fc.protectCode[channel];
          size_t n = 0;
          for (size_t j = 0; j < cm.size(); j++) {
            if (cm[j] == code && (j + 1 >= cm.size() || cm[j + 1] != code + 1)) n++;
          }
          return n;
        };
        int pick = -1;
        size_t fewest = SIZE_MAX;
        for (int j = 0; j < nfresh; j++) {
          int channel = fresh[j];
          if (fc.boundary[channel] < excess) continue;
          size_t n = breaks(channel);
          if (n < fewest) { fewest = n; pick = channel; }
        }
        for (int j = 0; j < nfresh; j++) {
          int channel = fresh[j];
          if (pick >= 0 && channel != pick) continue;
          protectedCodes[base + channel].insert((size_t)fc.protectCode[channel]);
          added++;
          any = true;
        }
      } else if (excess <= 0) {
        any = true;
      }
      if (!any) {
        stuck++;
        logD("tiazip cycle limit: frame %d of subsong %d stays over: %d cycles (ch1 %d, ch0 %d)", f, subsong, (int)fc.both, (int)fc.channel[1], (int)fc.channel[0]);
      }
    }
  }
  size_t totalProtected = 0;
  for (auto &p : protectedCodes) totalProtected += p.size();
  report = fmt::sprintf("worst frame %d cycles (budget %d, margin %d); %d frames over, %d of them cannot be helped; %d codes newly protected, %d in all",
    (int)worst, (int)budget, (int)margin, over, stuck, added, totalProtected);
  return added;
}

void DivExportTIAZip::writeDecodeOpsFile() {
  bool haveWeights = !cycleWeights.empty();
  if (!writeDecodeOps && !haveWeights) {
    return;
  }
  SafeWriter *ops = NULL;
  if (writeDecodeOps) {
    ops = new SafeWriter;
    ops->init();
    ops->writeText("# decode operations per frame and channel (channel 1 is decoded first); the last frame of a subsong is the loop\n");
    ops->writeText("subsong frame channel code");
    for (int i = 0; i < NUM_DECODE_OPS; i++) {
      ops->writeText(fmt::sprintf(" %s", DECODE_OP_NAMES[i]));
    }
    ops->writeText("\n");
  }
  SafeWriter *cycles = NULL;
  double budget = 0, margin = 0, gap = 0;
  if (haveWeights) {
    budget = cycleWeights["budget"];
    margin = cycleWeights.count("margin") ? cycleWeights["margin"] : 0;
    gap = cycleWeights.count("gap") ? cycleWeights["gap"] : 0;
    cycles = new SafeWriter;
    cycles->init();
    cycles->writeText(fmt::sprintf("# modelled decode cycles per frame; budget %d, margin %d\nsubsong frame ch1 ch0 both over\n", (int)budget, (int)margin));
  }
  size_t over = 0;
  double worst = 0, worstLoop = 0;
  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    size_t base = subsong * NUM_ZIP_CHANNELS;
    size_t stop1 = 0;
    std::vector<FrameCodes> frames = frameCodes(&codeSequences[base], stop1);
    for (size_t f = 0; f <= frames.size(); f++) {
      bool loop = f == frames.size();
      double ch[NUM_ZIP_CHANNELS];
      for (int channel = NUM_ZIP_CHANNELS - 1; channel >= 0; channel--) {
        size_t si = base + channel;
        long k = loop ? 0 : frames[f].code[channel];
        DecodeOps sum;
        if (k >= 0) {
          sum.add(codeBoundaryOps[si][k]);
          sum.add(codeOwnOps[si][k]);
        }
        if (loop && channel == 1) {
          sum.add(codeBoundaryOps[si][stop1]);
          sum.add(codeOwnOps[si][stop1]);
        }
        if (ops != NULL) {
          ops->writeText(fmt::sprintf("%d %d %d %d", subsong, f, channel, k));
          for (int i = 0; i < NUM_DECODE_OPS; i++) {
            ops->writeText(fmt::sprintf(" %d", sum.n[i]));
          }
          ops->writeText("\n");
        }
        if (haveWeights) {
          ch[channel] = (k < 0 ? cycleWeights[channel ? "c1_idle" : "c0_idle"] : cycleWeights[channel ? "c1_dec" : "c0_dec"]) + opCycles(sum);
        }
      }
      if (haveWeights) {
        double both = ch[1] + gap + ch[0];
        bool late = both + margin > budget;
        if (late) over++;
        if (both > worst) worst = both;
        if (loop) worstLoop = both;
        cycles->writeText(fmt::sprintf("%d %d %d %d %d %d\n", subsong, f, (int)ch[1], (int)ch[0], (int)both, late ? 1 : 0));
      }
    }
  }
  if (ops != NULL) {
    output.push_back(DivROMExportOutput("Track_ops.txt", ops));
  }
  if (cycles != NULL) {
    output.push_back(DivROMExportOutput("Track_cycles.txt", cycles));
    logI("tiazip cycles: worst frame %d, loop frame %d, budget %d, margin %d, %d frames over", (int)worst, (int)worstLoop, (int)budget, (int)margin, over);
  }
}

// forget everything assembleBitstreams and validateBitstreams made, to encode again
void DivExportTIAZip::resetEncoding() {
  dataCommandFrequencyMap.clear();
  dataCommandCodebook.clear();
  delete dataCommandCodeTree;
  dataCommandCodeTree = NULL;
  dataCommandCodes.clear();
  trackCommandFrequencyMap.clear();
  trackCommandCodebook.clear();
  delete trackCommandTree;
  trackCommandTree = NULL;
  trackCommandCodes.clear();
  controlFrequencyMap.clear();
  controlCodebook.clear();
  delete controlTree;
  controlTree = NULL;
  controlCodes.clear();
  volumeFrequencyMap.clear();
  volumeCodebook.clear();
  delete volumeTree;
  volumeTree = NULL;
  volumeCodes.clear();
  durationFrequencyMap.clear();
  durationCodebook.clear();
  delete durationTree;
  durationTree = NULL;
  durationCodes.clear();
  velocityFrequencyMap.clear();
  velocityCodebook.clear();
  delete velocityTree;
  velocityTree = NULL;
  velocityCodes.clear();
  jumpTypeFrequencyMap.clear();
  jumpTypeCodebook.clear();
  delete jumpTypeCodeTree;
  jumpTypeCodeTree = NULL;
  jumpTypeCodes.clear();
  initialControlMap.clear();
  initialFrequencyMap.clear();
  controlCodeMergeMap.clear();
  mergedFrequencyMap.clear();
  mergedFrequencyCodebooks.clear();
  for (auto &x : mergedFrequencyTrees) delete x.second;
  mergedFrequencyTrees.clear();
  mergedFrequencyCodes.clear();
  mergedControlMap.clear();
  mergedControlCodebooks.clear();
  for (auto &x : mergedControlTrees) delete x.second;
  mergedControlTrees.clear();
  mergedControlCodes.clear();
  jumpFrequencyMap.clear();
  gotoFrequencyMap.clear();
  jumpTableAddresses.clear();
  for (auto x : dataStreams) delete x;
  dataStreams.clear();
  for (auto x : trackStreams) delete x;
  trackStreams.clear();
}

// The player's tables for every codebook, laid out as writeBitstreams writes them (CODEBOOK_FIRST_VALUES and
// CODEBOOK_LENGTHS are parallel: one label offset indexes both), and for every symbol the cycles of
// audio_stream_read_symbol from lda #1 to rts, by running its code on the tables. Stream byte loads are left out
// (OP_HLOAD counts them). A symbol the run does not decode to its own CODES entry gets no cycles, with a warning.
// Returns how many symbols the player would not decode (every symbol, if the tables are out of step): writeBitstreams
// fails the export on any. A book of one symbol that the player loads with its own macro (lda #) has a 0-bit code
// and is not read at all; through a table (CONTROL_TABLE, CONTROL_FREQUENCY_TABLE, the jump types) it cannot be.
size_t DivExportTIAZip::computeHuffmanCycles() {
  huffmanCycles.clear();
  struct Book {
    const HuffmanTree *tree;
    const std::vector<CodebookEntry> *codebook;
    const std::map<AlphaCode, std::vector<bool>> *codes;
    bool ownMacro; // writeBitstreams reads it with writeCodebookMacro (or the span's lda #<CODE_STOP)
  };
  std::vector<Book> books;
  books.push_back({dataCommandCodeTree, &dataCommandCodebook, &dataCommandCodes, true});
  books.push_back({trackCommandTree, &trackCommandCodebook, &trackCommandCodes, true});
  for (auto &x : mergedControlCodebooks) {
    books.push_back({mergedControlTrees[x.first], &x.second, &mergedControlCodes[x.first], mergedControlCodebooks.size() == 1});
  }
  for (auto &x : mergedFrequencyCodebooks) {
    if (compressionLevel > 2 && x.first == 0) {
      continue; // read as literal bits
    }
    books.push_back({mergedFrequencyTrees[x.first], &x.second, &mergedFrequencyCodes[x.first], mergedFrequencyCodebooks.size() == 1});
  }
  books.push_back({volumeTree, &volumeCodebook, &volumeCodes, true});
  books.push_back({durationTree, &durationCodebook, &durationCodes, true});
  books.push_back({velocityTree, &velocityCodebook, &velocityCodes, true});
  books.push_back({jumpTypeCodeTree, &jumpTypeCodebook, &jumpTypeCodes, false});
  size_t symbols = 0;
  for (auto &b : books) symbols += b.codebook->size();
  size_t undecoded = 0;

  // the tables, as writeCodebookFirstValues, writeCodebookLengths and the CODES writers make them
  std::vector<int> first, lengths;
  std::vector<size_t> base, codesBase;
  size_t total = 0;
  for (auto &b : books) {
    base.push_back(first.size());
    codesBase.push_back(total);
    size_t lastHeight = 0;
    for (auto &entry : *b.codebook) {
      if (entry.height == lastHeight) continue;
      String bitcode = "1";
      auto it = b.codes->find(entry.code);
      if (it != b.codes->end()) {
        for (int i = it->second.size(); --i >= 0; ) bitcode += it->second.at(i) ? "1" : "0";
      }
      if (lastHeight == 0) {
        lastHeight = entry.height - 1;
      } else if (lastHeight == entry.height) {
        continue;
      }
      lastHeight += 1;
      while (lastHeight < entry.height) {
        first.push_back(std::stoi(bitcode.substr(0, lastHeight + 1), NULL, 2) & 0xff);
        lastHeight += 1;
      }
      first.push_back(std::stoi(bitcode, NULL, 2) & 0xff);
    }
    if (lastHeight > 0 && lastHeight < 7) first.push_back(0xff);
    size_t currentLength = 0;
    for (auto &entry : *b.codebook) {
      if (entry.height == 0) continue;
      if (currentLength == 0) currentLength = entry.height - 1;
      if (entry.height > currentLength) {
        currentLength += 1;
        while (entry.height > currentLength) {
          lengths.push_back(0);
          currentLength += 1;
        }
        lengths.push_back(total & 0xff);
      }
      total += 1;
    }
    if (currentLength > 0 && currentLength < 7) lengths.push_back(total & 0xff);
    if (first.size() != lengths.size()) {
      logW("tiazip: code tables out of step (%d first values, %d lengths)", first.size(), lengths.size());
      return symbols;
    }
  }
  first.push_back(0xff);
  lengths.push_back(0xff);
  first.push_back(0xff);
  lengths.push_back(0xff);

  for (size_t bi = 0; bi < books.size(); bi++) {
    auto &b = books[bi];
    if (b.tree == NULL) continue;
    auto &cycles = huffmanCycles[b.tree];
    size_t index = codesBase[bi];
    for (auto &entry : *b.codebook) {
      if (entry.height == 0) {
        // a 0-bit code: only a book of one symbol loaded by its own macro (lda #code) is read without a bit
        if (!(b.ownMacro && b.codebook->size() == 1)) {
          logW("tiazip: code %x has no bits, but the player reads its book through a table", entry.code);
          undecoded++;
        }
        continue;
      }
      size_t want = index++;
      auto it = b.codes->find(entry.code);
      if (it == b.codes->end()) continue;
      const std::vector<bool> &bits = it->second;
      size_t L = bits.size();
      int A = 1, C = 0, cyc = 2; // lda #1
      size_t y = base[bi], read = 0;
      bool ok = true;
      for (int guard = 0; guard < 64; guard++) {
        // _symbol_read_next_bit: lsr buf,x / bne (no load)
        if (read >= L || y + 1 >= first.size()) { ok = false; break; }
        cyc += 9;
        C = bits[L - 1 - read] ? 1 : 0;
        read++;
        int c7 = A >> 7; A = ((A << 1) | C) & 0xff; C = c7; cyc += 2;          // rol
        C = A >= first[y]; cyc += 4;                                         // cmp FIRST,y
        if (!C) { cyc += 3; continue; }                                      // bcc next bit
        cyc += 2;
        C = A >> 7; A = (A << 1) & 0xff; cyc += 2;                           // asl
        bool shift = false;
        if (C) {
          cyc += 3;                                                          // bcs read symbol
        } else {
          cyc += 2;
          C = A >= first[y + 1]; cyc += 4;                                   // cmp FIRST+1,y
          if (C) { cyc += 3; shift = true; } else { cyc += 2; }
        }
        if (!shift) {
          int c0 = A & 1; A = (A >> 1) | (C << 7); C = c0; cyc += 2;         // ror
          int t = A + lengths[y] + C; A = t & 0xff; C = t > 0xff; cyc += 4;  // adc LENGTHS,y
          C = 1; cyc += 2;                                                   // sec
          t = A - first[y] - (1 - C); A = t & 0xff; cyc += 4;                // sbc FIRST,y
          cyc += 2 + 4 + 6;                                                  // tay, lda CODES,y, rts
          if ((size_t)A != want || read != L) ok = false;
          break;
        }
        // _symbol_read_next_bit_shift
        y++; cyc += 2;                                                       // iny
        int c0 = A & 1; A = (A >> 1) | (C << 7); C = c0; cyc += 2;           // ror
        C = A >= lengths[y]; cyc += 4;                                       // cmp LENGTHS,y
        if (C) { cyc += 3; continue; }                                       // bcs next bit
        cyc += 2;
        y++; cyc += 2 + 4;                                                   // iny, bit (skips lda #1)
      }
      if (ok) {
        cycles[entry.code] = cyc;
      } else {
        logW("tiazip: decode cycles of code %x not worked out", entry.code);
        undecoded++;
      }
    }
  }
  return undecoded;
}

// ---------------------------------------------------------------------------------------------------------------
// search (plan 3 of the tiazip experiments), search=true
//
// The state of a stream is its copy map: for each position, the stored code it plays (its leftmost copy). Any copy
// map whose codes play the song's registers is a valid tiazip stream, so every candidate is correct by
// construction; labelCopyMap turns one into the data and track sequences. The search starts from the greedy
// encoding (with finding 2), chooses the hold length, pitch tables, jump-type codes and jump table by exact size,
// then anneals the copy maps (finding 1). With cycleLimit, a boundary between two positions can be fused: the
// player must pass it with no branch point. Late frames fuse the boundary their jump is on.
// ---------------------------------------------------------------------------------------------------------------

// bytes of the export as writeBitstreams counts them ('; Compressed Bytes'), without writing it
size_t DivExportTIAZip::totalBytes() {
  size_t total = 0;
  for (auto x : dataStreams) total += x->bytesUsed();
  for (auto x : trackStreams) total += x->bytesUsed();
  total += 2 * jumpTableAddresses.size();
  SafeWriter *w = new SafeWriter;
  w->init();
  total += writeCodebookTables(w, true);
  w->finish();
  delete w;
  return total;
}

// the greedy copy map with finding 2: at each position the longest earlier match, overlap allowed (the copy may
// run past the position it starts at), clipped at protected codes instead of refused
void DivExportTIAZip::greedyCopyMap(
  size_t subsong,
  int channel,
  const std::vector<AlphaCode> &codeSequence,
  const std::set<size_t> &protect,
  std::vector<size_t> &copyMap
) {
  size_t si = subsong * NUM_ZIP_CHANNELS + channel;
  size_t n = codeSequence.size();
  auto &best = priorMatches[si];
  if (best.size() != n) {
    // longest earlier match at every position, the earliest of the longest: lcp(i, j) = lcp(i + 1, j + 1) + 1
    best.assign(n, std::pair<unsigned short, unsigned short>(0, 0));
    std::vector<unsigned short> row(n + 1, 0);
    for (size_t i = n; i-- > 0; ) {
      unsigned short bl = 0, bj = 0;
      for (size_t j = 0; j < i; j++) {
        unsigned short l = codeSequence[i] == codeSequence[j] ? (unsigned short)(row[j + 1] + 1) : 0;
        row[j] = l;
        if (l > bl) { bl = l; bj = j; }
      }
      row[i] = 0;
      best[i] = std::pair<unsigned short, unsigned short>(bj, bl);
    }
  }
  std::vector<size_t> cum(n + 1, 0);
  for (size_t i = 0; i < n; i++) {
    cum[i + 1] = cum[i] + CODE_TYPE_WEIGHTS.at(GET_CODE_TYPE(codeSequence[i]));
  }
  copyMap.assign(n, 0);
  for (size_t i = 0; i < n; ) {
    size_t j = best[i].first, len = best[i].second;
    if (!protect.empty()) {
      if (i > 0 && protect.count(copyMap[i - 1])) {
        // a protected code must be followed by the code after it
        j = copyMap[i - 1] + 1;
        len = 0;
        if (j < i) {
          while (i + len < n && codeSequence[j + len] == codeSequence[i + len]) len++;
        }
      }
      // the copy map a copy of j at i would give position x (x >= i: inside the copy itself)
      auto cm = [&](size_t x) {
        while (x >= i) x -= i - j;
        return copyMap[x];
      };
      while (len > 0 && protect.count(cm(j + len - 1))) len--;
    }
    if (compressionLevel > 0 && len > (size_t)minSpanLength && cum[j + len] - cum[j] > branchWeight) {
      for (size_t t = 0; t < len; t++) {
        copyMap[i + t] = copyMap[j + t];
      }
      i += len;
    } else {
      copyMap[i] = i;
      i++;
    }
  }
}

// the data and track sequences of a copy map. With searchLabel, a stored code falls through to the next stored
// code: with copies between them, the default would jump there.
void DivExportTIAZip::labelCopyMap(
  size_t subsong,
  int channel,
  const std::vector<AlphaCode> &codeSequence,
  const std::vector<size_t> &copyMap,
  std::vector<AlphaCode> &compressedCodeSequence,
  std::vector<AlphaCode> &trackSequence,
  std::map<size_t, size_t> &trackPositionMap
) {
  size_t n = copyMap.size();
  const size_t NONE = SIZE_MAX;
  std::vector<size_t> fall(n, NONE);
  {
    size_t next = NONE;
    for (size_t k = n; k-- > 0; ) {
      if (copyMap[k] != k) continue;
      fall[k] = searchLabel ? next : (k + 1 < n && copyMap[k + 1] == k + 1 ? k + 1 : NONE);
      next = k;
    }
  }
  std::vector<std::map<size_t, size_t>> branch(n);
  for (size_t k = 1; k < n; k++) {
    branch[copyMap[k - 1]][copyMap[k]]++;
  }
  std::vector<size_t> skip(n, NONE);
  for (size_t r = 0; r < n; r++) {
    if (copyMap[r] != r) continue;
    size_t most = 0;
    for (auto &x : branch[r]) {
      if (x.first != fall[r] && x.second > most) {
        most = x.second;
        skip[r] = x.first;
      }
    }
  }
  if (searchSkip) {
    // finding 10: the pointer stored at a branch point goes to the target that most often needs one, leaving out the
    // ways a return already reaches (the player's last and furthest return points)
    std::vector<size_t> nextRoot(n, NONE);
    {
      size_t next = NONE;
      for (size_t k = n; k-- > 0; ) {
        if (copyMap[k] != k) continue;
        nextRoot[k] = next;
        next = k;
      }
    }
    std::vector<std::map<size_t, size_t>> need(n);
    size_t last = NONE, mx = NONE;
    for (size_t k = 0; k + 1 < n; k++) {
      size_t r = copyMap[k], to = copyMap[k + 1];
      if (skip[r] == NONE) continue;
      if (branch[r].size() < 2) {
        last = r;
        if (mx == NONE || r > mx) mx = r;
        continue;
      }
      if (to == fall[r]) continue;
      bool returnable = (last != NONE && to == nextRoot[last]) || (returnFF && mx != NONE && to == nextRoot[mx]);
      if (!returnable) need[r][to]++;
      if (to == skip[r] || !returnable) {
        last = r;
        if (mx == NONE || r > mx) mx = r;
      }
    }
    for (size_t r = 0; r < n; r++) {
      if (copyMap[r] != r || skip[r] == NONE || branch[r].size() < 2) continue;
      size_t most = 0;
      for (auto &x : need[r]) {
        if (x.second > most) {
          most = x.second;
          skip[r] = x.first;
        }
      }
    }
  }
  std::vector<size_t> labels(n, 0);
  compressedCodeSequence.clear();
  trackSequence.clear();
  trackPositionMap.clear();
  for (size_t r = 0; r < n; r++) {
    if (copyMap[r] != r) continue;
    labels[r] = compressedCodeSequence.size();
    if (codeSequence[r] == CODE_STOP) {
      compressedCodeSequence.emplace_back(CODE_BRANCH_POINT);
      continue;
    }
    compressedCodeSequence.emplace_back(codeSequence[r]);
    if (skip[r] != NONE) {
      compressedCodeSequence.emplace_back(branch[r].size() < 2 ? CODE_TAKE_DATA_JUMP : CODE_BRANCH_POINT);
      compressedCodeSequence.emplace_back(CODE_JUMP(subsong, channel, skip[r]));
    }
  }
  for (size_t k = 0; k + 1 < n; k++) {
    size_t r = copyMap[k], to = copyMap[k + 1];
    if (skip[r] == NONE || branch[r].size() < 2) continue;
    if (to == skip[r]) {
      trackSequence.emplace_back(CODE_TAKE_DATA_JUMP);
    } else if (to == fall[r]) {
      trackSequence.emplace_back(CODE_SKIP);
    } else {
      trackSequence.emplace_back(CODE_TAKE_TRACK_JUMP);
      trackSequence.emplace_back(CODE_JUMP(subsong, channel, to));
    }
  }
  trackSequence.emplace_back(CODE_STOP);
  for (auto &c : compressedCodeSequence) {
    if (GET_CODE_TYPE(c) == CODE_TYPE::JUMP) c = CODE_JUMP(subsong, channel, labels[GET_CODE_JUMP_INDEX(c)]);
  }
  for (auto &c : trackSequence) {
    if (GET_CODE_TYPE(c) == CODE_TYPE::JUMP) c = CODE_JUMP(subsong, channel, labels[GET_CODE_JUMP_INDEX(c)]);
  }
  rewriteReturns(compressedCodeSequence, trackSequence, trackPositionMap);
}

// the assembly with the jump-type codes (finding 6) and the jump table (finding 9) that make the fewest bytes.
// Every choice is tried in full; the default is always one of them.
size_t DivExportTIAZip::assembleSearch() {
  // a code of 0 bits (a codebook of one symbol) cannot be read by the player: such an assembly loses to any other
  auto zeroBits = [&]() {
    std::vector<const std::map<AlphaCode, std::vector<bool>> *> books = {&dataCommandCodes, &trackCommandCodes, &volumeCodes, &durationCodes, &velocityCodes, &jumpTypeCodes};
    for (auto &x : mergedControlCodes) books.push_back(&x.second);
    for (auto &x : mergedFrequencyCodes) {
      if (!(compressionLevel > 2 && x.first == 0)) books.push_back(&x.second);
    }
    for (auto b : books) {
      for (auto &c : *b) {
        if (c.second.empty()) return true;
      }
    }
    return false;
  };
  auto trial = [&]() {
    resetEncoding();
    try {
      assembleBitstreams();
    } catch (std::out_of_range &) {
      return SIZE_MAX; // a jump type with no code
    }
    if (zeroBits()) {
      logW("tiazip search: an assembly with a code of 0 bits");
      return SIZE_MAX - 1;
    }
    return totalBytes();
  };
  if (assembleFixed) {
    // inside the annealing: the choices made last time
    return trial();
  }
  jumpTypeWeights.clear();
  jumpMinUses = 2;
  jumpMapBits = addressIndexBits = conf.getInt("jumpMapBits", 5);
  size_t best = trial();
  std::map<AlphaCode, size_t> counts = lastJumpTypeCounts;
  std::map<AlphaCode, size_t> bestWeights;
  int bestUses = 2, bestBits = jumpMapBits;
  if (searchJumpTypes) {
    std::vector<std::map<AlphaCode, size_t>> candidates;
    const AlphaCode types[3] = {JUMP_POINTER_TYPE::SHORT, JUMP_POINTER_TYPE::INDEX, JUMP_POINTER_TYPE::LONG};
    // three codes: one of them 1 bit, the others 2
    for (int one = 0; one < 3; one++) {
      std::map<AlphaCode, size_t> w;
      size_t other = 100;
      for (int t = 0; t < 3; t++) {
        if (t == one) {
          w[types[t]] = 200;
        } else {
          w[types[t]] = other;
          other = 50;
        }
      }
      candidates.push_back(w);
    }
    // a type with no pointer needs no code
    for (int t = 0; t < 3; t++) {
      if (counts[types[t]] > 0) continue;
      std::map<AlphaCode, size_t> w;
      for (int u = 0; u < 3; u++) if (u != t) w[types[u]] = counts[types[u]] + 1;
      candidates.push_back(w);
    }
    for (auto &w : candidates) {
      jumpTypeWeights = w;
      size_t bytes = trial();
      if (bytes < best) { best = bytes; bestWeights = w; }
    }
    jumpTypeWeights = bestWeights;
  }
  if (searchJumpMap) {
    // the index bits, then the uses an entry needs
    int start = bestBits;
    for (int bits = 3; bits <= 7; bits++) {
      if (bits == start) continue;
      jumpMapBits = addressIndexBits = bits;
      size_t bytes = trial();
      if (bytes < best) { best = bytes; bestBits = bits; }
    }
    jumpMapBits = addressIndexBits = bestBits;
    for (int uses = 3; uses <= 4; uses++) {
      jumpMinUses = uses;
      size_t bytes = trial();
      if (bytes < best) { best = bytes; bestUses = uses; }
    }
    jumpMinUses = bestUses;
  }
  size_t bytes = trial();
  assert(bytes == best);
  return bytes;
}

// label every stream from copyMaps, check it, assemble it and decode it (the cycle model); returns its bytes
size_t DivExportTIAZip::encodeFromCopyMaps(bool withCycles) {
  size_t numStreams = codeSequences.size();
  compressedCodeSequences.assign(numStreams, std::vector<AlphaCode>());
  trackSequences.assign(numStreams, std::vector<AlphaCode>());
  trackPositionMaps.assign(numStreams, std::map<size_t, size_t>());
  playedSequences.assign(numStreams, std::vector<AlphaCode>());
  for (size_t si = 0; si < numStreams; si++) {
    const std::vector<AlphaCode> &codes = codeSequences[si];
    const std::vector<size_t> &cm = copyMaps[si];
    std::vector<AlphaCode> &played = playedSequences[si];
    played.resize(codes.size());
    for (size_t k = 0; k < codes.size(); k++) {
      played[k] = codes[cm[k]];
    }
    labelCopyMap(si / NUM_ZIP_CHANNELS, si % NUM_ZIP_CHANNELS, codes, cm, compressedCodeSequences[si], trackSequences[si], trackPositionMaps[si]);
    validateCodeSequence(si / NUM_ZIP_CHANNELS, si % NUM_ZIP_CHANNELS, played, compressedCodeSequences[si], trackSequences[si]);
  }
  checkPlayedRegisters();
  // finding 3: a frequency read with the pitch table of the control playing then, not of the one the stored code saw
  groupTogether.clear();
  for (size_t si = 0; si < numStreams; si++) {
    unsigned char cx = 0, pcx = 0;
    for (size_t k = 0; k < codeSequences[si].size(); k++) {
      AlphaCode p = playedSequences[si][k];
      if (GET_CODE_TYPE(p) == CODE_TYPE::WRITE_REGISTERS && GET_CODE_WRITE_FC(p) && !GET_CODE_WRITE_CC(p) && GET_CODE_WRITE_CX(p) != cx) {
        int a = GET_CODE_WRITE_CX(p), b = cx;
        groupTogether.insert(std::pair<int, int>(std::min(a, b), std::max(a, b)));
      }
      AlphaCode c = codeSequences[si][k];
      if (GET_CODE_TYPE(c) == CODE_TYPE::WRITE_REGISTERS) {
        if (backCommand && (GET_CODE_WRITE_CC(c) || GET_CODE_WRITE_FC(c))) pcx = cx;
        if (GET_CODE_WRITE_CC(c)) cx = GET_CODE_WRITE_CX(c);
      } else if (GET_CODE_TYPE(c) == CODE_TYPE::BACK) {
        std::swap(cx, pcx);
      }
    }
  }
  size_t bytes = assembleSearch();
  if (withCycles) {
    validateBitstreams();
  }
  return bytes;
}

// the greedy encoding of every stream with the cycle limit, as encodeGreedyRounds but with the search's matches,
// labels and assembly; returns its bytes
size_t DivExportTIAZip::searchGreedy(
  const std::vector<AlphaCode> &alphabet,
  const std::map<AlphaCode, AlphaChar> &index,
  const std::map<AlphaChar, size_t> &alphaCharWeights
) {
  size_t numStreams = codeSequences.size();
  protectedCodes.assign(numStreams, std::set<size_t>());
  copyMaps.assign(numStreams, std::vector<size_t>());
  priorMatches.assign(numStreams, std::vector<std::pair<unsigned short, unsigned short>>());
  size_t bytes = 0;
  for (int round = 0; ; round++) {
    for (size_t si = 0; si < numStreams; si++) {
      size_t subsong = si / NUM_ZIP_CHANNELS;
      int channel = si % NUM_ZIP_CHANNELS;
      if (overlapMatches) {
        greedyCopyMap(subsong, channel, codeSequences[si], protectedCodes[si], copyMaps[si]);
      } else {
        std::vector<AlphaCode> cs, ts;
        std::map<size_t, size_t> tp;
        compressCodeSequence(subsong, channel, alphabet, index, alphaCharWeights, branchWeight, codeSequences[si], cs, ts, tp, protectedCodes[si], copyMaps[si]);
      }
    }
    bytes = encodeFromCopyMaps(true);
    if (!cycleLimit) {
      break;
    }
    String report;
    size_t added = applyCycleLimit(report);
    logI("tiazip search: greedy cycle limit round %d: %d bytes; %s", round, bytes, report);
    if (added == 0 || round >= 400) {
      break;
    }
  }
  return bytes;
}

// the register writes of the played codes must be the song's, code by code: control, frequency, volume and (with
// back) the note before. Finding 3 lets a stored code stand in for another; this checks every one of them.
void DivExportTIAZip::checkPlayedRegisters() {
  for (size_t si = 0; si < codeSequences.size(); si++) {
    const std::vector<AlphaCode> &want = codeSequences[si];
    const std::vector<AlphaCode> &got = playedSequences[si];
    unsigned char s[2][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}}; // cx fx pcx pfx
    unsigned short v[2] = {0, 0};
    for (size_t k = 0; k < want.size(); k++) {
      const AlphaCode codes[2] = {want[k], got[k]};
      for (int w = 0; w < 2; w++) {
        AlphaCode c = codes[w];
        CODE_TYPE type = GET_CODE_TYPE(c);
        if (type == CODE_TYPE::WRITE_REGISTERS) {
          bool cc = GET_CODE_WRITE_CC(c), fc = GET_CODE_WRITE_FC(c), vc = GET_CODE_WRITE_VC(c);
          if (backCommand && (cc || fc)) { s[w][2] = s[w][0]; s[w][3] = s[w][1]; }
          if (cc) s[w][0] = GET_CODE_WRITE_CX(c);
          if (fc) s[w][1] = GET_CODE_WRITE_FX(c);
          if (vc) v[w] = 0x100 | GET_CODE_WRITE_VX(c);
        } else if (type == CODE_TYPE::BACK) {
          std::swap(s[w][0], s[w][2]);
          std::swap(s[w][1], s[w][3]);
          v[w] = 0x100 | GET_CODE_WRITE_VX(c);
        } else if (type == CODE_TYPE::SUSTAIN || type == CODE_TYPE::STOP) {
          v[w] &= 0xff; // a hold writes no volume
        } else {
          v[w] = 0x200 | (c & 0xff); // nothing else is expected here: make it differ unless the codes are equal
        }
      }
      if (GET_CODE_TYPE(want[k]) != GET_CODE_TYPE(got[k]) || memcmp(s[0], s[1], 4) != 0 || v[0] != v[1]) {
        logE("tiazip search: stream %d position %d plays %016x for %016x", si, k, got[k], want[k]);
        assert(false);
      }
      v[0] &= 0xff;
      v[1] &= 0xff;
    }
  }
}

// finding 5: the pitch tables of every grouping of the waveforms (9 or fewer), by exact size: Huffman bits and
// table bytes. Group 0 is the 5-bit literal. Waveforms in groupTogether (finding 3) share a group.
void DivExportTIAZip::computeMergedFrequenciesSearch() {
  std::vector<AlphaCode> waves;
  for (auto &x : initialFrequencyMap) {
    size_t n = 0;
    for (auto &f : x.second) n += f.second;
    if (n > 0) waves.push_back(x.first);
  }
  if (waves.empty() || waves.size() > 9) {
    computeMergedFrequenciesDefault();
    return;
  }
  size_t W = waves.size();
  std::map<unsigned, double> memo;
  auto groupCost = [&](unsigned mask) {
    auto it = memo.find(mask);
    if (it != memo.end()) return it->second;
    std::map<AlphaCode, size_t> merged;
    for (size_t w = 0; w < W; w++) {
      if (!(mask & (1u << w))) continue;
      for (auto &f : initialFrequencyMap[waves[w]]) {
        if (f.second > 0) merged[f.first] += f.second;
      }
    }
    std::vector<CodebookEntry> codebook;
    std::map<AlphaCode, std::vector<bool>> codes;
    if (merged.size() < 2) {
      // one pitch only: its code would be 0 bits, which the player cannot read
      memo[mask] = 1e18;
      return 1e18;
    }
    HuffmanTree *tree = buildHuffmanTree(merged, 128, 0, 7, 0, codebook);
    double bits = 0;
    if (tree != NULL) {
      tree->buildIndex(codes);
      for (auto &f : merged) bits += (double)f.second * codes[f.first].size();
      SafeWriter *w = new SafeWriter;
      w->init();
      size_t total = 0;
      bits += 8.0 * writeCodebookFirstValues(w, "a", codebook, codes);
      bits += 8.0 * writeCodebookLengths(w, "a", codebook, total);
      bits += 8.0 * writeDataCodes(w, "a", codebook, codes);
      w->finish();
      delete w;
      delete tree;
    } else {
      bits = 1e18;
    }
    memo[mask] = bits;
    return bits;
  };
  std::vector<double> literal(W, 0);
  for (size_t w = 0; w < W; w++) {
    for (auto &f : initialFrequencyMap[waves[w]]) literal[w] += 5.0 * f.second;
  }
  std::vector<int> assign(W, 0), bestAssign(W, 0);
  double best = -1;
  std::function<void(size_t, int)> rec = [&](size_t w, int groups) {
    if (w == W) {
      if (groups == 0) return; // the all-literal layout has no table path in the player
      for (auto &p : groupTogether) {
        int a = -1, b = -1;
        for (size_t v = 0; v < W; v++) {
          if ((int)waves[v] == p.first) a = assign[v];
          if ((int)waves[v] == p.second) b = assign[v];
        }
        if (a != b) return;
      }
      double cost = 0;
      for (int g = 1; g <= groups; g++) {
        unsigned mask = 0;
        for (size_t v = 0; v < W; v++) if (assign[v] == g) mask |= 1u << v;
        cost += groupCost(mask);
      }
      if (cost >= 1e18) return;
      for (size_t v = 0; v < W; v++) if (assign[v] == 0) cost += literal[v];
      if (best < 0 || cost < best) {
        best = cost;
        bestAssign = assign;
      }
      return;
    }
    for (int g = 0; g <= groups + 1; g++) {
      assign[w] = g;
      rec(w + 1, g == groups + 1 ? groups + 1 : groups);
    }
  };
  rec(0, 0);
  if (best < 0) {
    computeMergedFrequenciesDefault();
    return;
  }
  for (size_t i = 0; i < 16; i++) {
    controlCodeMergeMap[i] = 0;
  }
  for (size_t w = 0; w < W; w++) {
    controlCodeMergeMap[waves[w]] = bestAssign[w];
  }
  for (auto &x : initialFrequencyMap) {
    AlphaCode g = controlCodeMergeMap[x.first];
    for (auto &f : x.second) {
      mergedFrequencyMap[g][f.first] += f.second;
    }
  }
  for (auto &x : initialControlMap) {
    for (auto &f : x.second) {
      mergedControlMap[x.first][f.first] += f.second;
    }
  }
  for (size_t i = 0; i < 32; i++) {
    mergedFrequencyMap[0][i] = 1;
  }
}

// applyCycleLimit for the annealing: each late frame isolates the position before the boundary whose jump makes it
// late (isolatedPositions): that position is stored, alone (no other position plays its code), and the position
// after it is stored right after it, so the player passes the boundary with no branch point.
size_t DivExportTIAZip::searchCycleLimit(String &report, size_t &over) {
  double budget = cycleWeights["budget"];
  double margin = cycleWeights.count("margin") ? cycleWeights["margin"] : 0;
  double gap = cycleWeights.count("gap") ? cycleWeights["gap"] : 0;
  size_t added = 0, stuck = 0;
  over = 0;
  double worst = 0;
  for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
    size_t base = subsong * NUM_ZIP_CHANNELS;
    size_t stop1 = 0;
    std::vector<FrameCodes> frames = frameCodes(&codeSequences[base], stop1);
    for (size_t f = 0; f <= frames.size(); f++) {
      bool loop = f == frames.size();
      double both = gap, boundary[2] = {0, 0};
      long position[2] = {-1, -1};
      for (int channel = 0; channel < (int)NUM_ZIP_CHANNELS; channel++) {
        size_t si = base + channel;
        long k = loop ? 0 : frames[f].code[channel];
        if (k < 0) {
          both += cycleWeights[channel ? "c1_idle" : "c0_idle"];
          continue;
        }
        both += cycleWeights[channel ? "c1_dec" : "c0_dec"] + opCycles(codeBoundaryOps[si][k]) + opCycles(codeOwnOps[si][k]);
        if (k > 0) {
          boundary[channel] = opCycles(codeBoundaryOps[si][k]);
          position[channel] = k - 1;
        }
        if (loop && channel == 1) {
          both += opCycles(codeBoundaryOps[si][stop1]) + opCycles(codeOwnOps[si][stop1]);
          boundary[channel] = opCycles(codeBoundaryOps[si][stop1]);
          position[channel] = stop1 > 0 ? (long)stop1 - 1 : -1;
        }
      }
      if (both > worst) worst = both;
      double excess = both + margin - budget;
      if (excess <= 0) continue;
      over++;
      int fresh[2], nfresh = 0;
      for (int channel = 0; channel < 2; channel++) {
        if (position[channel] < 0 || boundary[channel] <= 0) continue;
        if (isolatedPositions[base + channel].count((size_t)position[channel])) {
          excess -= boundary[channel];
        } else {
          fresh[nfresh++] = channel;
        }
      }
      if (excess <= 0 || nfresh == 0) {
        if (excess > 0) stuck++;
        continue;
      }
      // one boundary if one is enough (the larger), else both
      int pick = -1;
      for (int j = 0; j < nfresh; j++) {
        int channel = fresh[j];
        if (boundary[channel] >= excess && (pick < 0 || boundary[channel] > boundary[pick])) pick = channel;
      }
      for (int j = 0; j < nfresh; j++) {
        int channel = fresh[j];
        if (pick >= 0 && channel != pick) continue;
        isolatedPositions[base + channel].insert((size_t)position[channel]);
        added++;
      }
    }
  }
  size_t total = 0;
  for (auto &p : isolatedPositions) total += p.size();
  report = fmt::sprintf("worst frame %d cycles; %d frames over, %d of them cannot be helped; %d positions newly isolated, %d in all",
    (int)worst, over, stuck, added, total);
  return added;
}

// finding 1: simulated annealing over the copy maps of all streams, scored in bits with the code lengths of the last
// exact assembly (refreshed every 5000 moves). The best state is kept by exact size. With cycleLimit, every round
// ends with the late frames sealed and repaired, so it can only end on time.
void DivExportTIAZip::annealCopyMaps() {
  size_t numStreams = codeSequences.size();
  std::vector<int> sBegin(numStreams), sEnd(numStreams);
  int n = 0;
  for (size_t si = 0; si < numStreams; si++) {
    sBegin[si] = n;
    n += codeSequences[si].size();
    sEnd[si] = n;
  }
  std::vector<int> strm(n);
  std::vector<AlphaCode> tok(n);
  // player state before and after each position's own code: cx fx pcx pfx
  std::vector<uint32_t> before(n), after(n);
  for (size_t si = 0; si < numStreams; si++) {
    uint8_t cx = 0, fx = 0, pcx = 0, pfx = 0;
    for (int k = sBegin[si]; k < sEnd[si]; k++) {
      strm[k] = si;
      AlphaCode c = codeSequences[si][k - sBegin[si]];
      tok[k] = c;
      before[k] = cx | fx << 8 | pcx << 16 | pfx << 24;
      CODE_TYPE type = GET_CODE_TYPE(c);
      if (type == CODE_TYPE::WRITE_REGISTERS) {
        bool cc = GET_CODE_WRITE_CC(c), fc = GET_CODE_WRITE_FC(c);
        if (backCommand && (cc || fc)) { pcx = cx; pfx = fx; }
        if (cc) cx = GET_CODE_WRITE_CX(c);
        if (fc) fx = GET_CODE_WRITE_FX(c);
      } else if (type == CODE_TYPE::BACK) {
        std::swap(cx, pcx);
        std::swap(fx, pfx);
      }
      after[k] = cx | fx << 8 | pcx << 16 | pfx << 24;
    }
  }
  bool semNow = false; // finding 3 in this round
  auto valid = [&](int r, int k) -> bool {
    AlphaCode a = tok[r], b = tok[k];
    if (a == b) return true;
    if (!semNow) return false;
    if (GET_CODE_TYPE(a) != CODE_TYPE::WRITE_REGISTERS || GET_CODE_TYPE(b) != CODE_TYPE::WRITE_REGISTERS) return false;
    if (GET_CODE_WRITE_VC(a) != GET_CODE_WRITE_VC(b) || GET_CODE_WRITE_VX(a) != GET_CODE_WRITE_VX(b)) return false;
    bool cc = GET_CODE_WRITE_CC(a), fc = GET_CODE_WRITE_FC(a);
    uint8_t cx = before[k] & 0xff, fx = (before[k] >> 8) & 0xff, pcx = (before[k] >> 16) & 0xff, pfx = before[k] >> 24;
    if (fc && !cc && controlCodeMergeMap.at(GET_CODE_WRITE_CX(a)) != controlCodeMergeMap.at(cx)) return false;
    if (backCommand && (cc || fc)) { pcx = cx; pfx = fx; }
    if (cc) cx = GET_CODE_WRITE_CX(a);
    if (fc) fx = GET_CODE_WRITE_FX(a);
    return (uint32_t)(cx | fx << 8 | pcx << 16 | pfx << 24) == after[k];
  };
  // share partners: positions whose codes can be equal (same stream; for writes, same registers after)
  std::map<std::pair<uint64_t, uint64_t>, std::vector<int>> byKey, bySem;
  for (int k = 0; k < n; k++) {
    AlphaCode c = tok[k];
    std::pair<uint64_t, uint64_t> key((uint64_t)strm[k], c);
    byKey[key].push_back(k);
    if (GET_CODE_TYPE(c) == CODE_TYPE::WRITE_REGISTERS) {
      key.second = ((uint64_t)1 << 63) | ((uint64_t)after[k] << 24) | (GET_CODE_WRITE_VC(c) << 8) | GET_CODE_WRITE_VX(c);
    }
    bySem[key].push_back(k);
  }
  std::vector<std::vector<int> *> bucketExact(n), bucketSem(n);
  for (auto &x : byKey) {
    for (int k : x.second) bucketExact[k] = &x.second;
  }
  for (auto &x : bySem) {
    for (int k : x.second) bucketSem[k] = &x.second;
  }
  std::vector<std::vector<int> *> *bucket = &bucketExact;

  // the state
  std::vector<int> c(n);
  for (size_t si = 0; si < numStreams; si++) {
    for (int k = sBegin[si]; k < sEnd[si]; k++) c[k] = sBegin[si] + copyMaps[si][k - sBegin[si]];
  }
  auto toCopyMaps = [&](const std::vector<int> &x) {
    for (size_t si = 0; si < numStreams; si++) {
      copyMaps[si].resize(sEnd[si] - sBegin[si]);
      for (int k = sBegin[si]; k < sEnd[si]; k++) copyMaps[si][k - sBegin[si]] = x[k] - sBegin[si];
    }
  };
  // cycle limit. Sealed positions (the greedy's protected codes): their stored code is followed by the code after
  // it wherever it plays. Isolated positions (late frames of the search): stored alone, the next position stored
  // right after.
  std::vector<char> sealed(n, 0), iso(n, 0);
  auto loadSealed = [&]() {
    std::fill(sealed.begin(), sealed.end(), 0);
    std::fill(iso.begin(), iso.end(), 0);
    for (size_t si = 0; si < numStreams; si++) {
      for (size_t k : sealedPositions[si]) sealed[sBegin[si] + k] = 1;
      for (size_t k : isolatedPositions[si]) iso[sBegin[si] + k] = 1;
    }
  };
  std::vector<char> sealedRoot(n, 0);
  std::vector<int> members(n, 0);
  auto sealsHold = [&](const std::vector<int> &x, int b, int e) {
    for (int k = b; k < e; k++) { sealedRoot[x[k]] = 0; members[x[k]] = 0; }
    for (int k = b; k < e; k++) { if (sealed[k]) sealedRoot[x[k]] = 1; members[x[k]]++; }
    for (int k = b; k < e; k++) {
      if (sealedRoot[x[k]] && (k + 1 >= e || x[k + 1] != x[k] + 1)) return false;
      if (iso[k] && (x[k] != k || members[k] != 1 || k + 1 >= e || x[k + 1] != k + 1)) return false;
    }
    return true;
  };
  // repair, by storing codes only (a position that becomes stored was a copy, so no other position plays it)
  auto repair = [&](std::vector<int> &x) {
    size_t stored = 0;
    for (size_t si = 0; si < numStreams; si++) {
      int b = sBegin[si], e = sEnd[si];
      for (int pass = 0; pass < 1000 && !sealsHold(x, b, e); pass++) {
        for (int k = b; k + 1 < e; k++) {
          if (iso[k]) {
            if (x[k] != k) {
              x[k] = k;
              stored++;
            } else if (members[k] > 1) {
              // its copies move to the first of them, or are stored where that one cannot stand in
              int nr = -1;
              for (int q = k + 1; q < e; q++) {
                if (x[q] != k) continue;
                if (nr < 0) nr = q;
                x[q] = valid(nr, q) ? nr : q;
                if (x[q] == q && q != nr) stored++;
              }
              stored++;
            }
            if (x[k + 1] != k + 1) {
              x[k + 1] = k + 1;
              stored++;
            }
            continue;
          }
          int r = x[k];
          if (!sealedRoot[r] || x[k + 1] == r + 1) continue;
          if (r != k) {
            x[k] = k;
            stored++;
            if (!sealed[k]) continue;
          }
          if (x[k + 1] != k + 1) {
            x[k + 1] = k + 1;
            stored++;
          }
        }
      }
    }
    return stored;
  };

  // costs, from the last exact assembly
  std::vector<double> tokBits(n, 0);
  double cmdG = 4, cmdB = 4, trkD = 2, trkK = 2, trkRL = 4, trkRF = 4, trkT = 3, jtS = 1, jtI = 2, jtL = 2;
  int indexBits = 5, maxEntries = 32, minUses = 2;
  auto len = [](const std::map<AlphaCode, std::vector<bool>> &codes, AlphaCode x) -> double {
    auto it = codes.find(x);
    return it == codes.end() ? 8.0 : (double)it->second.size();
  };
  auto loadCosts = [&]() {
    for (int k = 0; k < n; k++) {
      AlphaCode t = tok[k];
      int channel = strm[k] % NUM_ZIP_CHANNELS;
      double b = 0;
      switch (GET_CODE_TYPE(t)) {
        case CODE_TYPE::WRITE_REGISTERS: {
          b = len(dataCommandCodes, GET_CODE_WRITE_REGISTERS_MASKED(t));
          unsigned char cx = GET_CODE_WRITE_CX(t);
          if (GET_CODE_WRITE_CC(t)) {
            auto it = mergedControlCodes.find(channel);
            b += it == mergedControlCodes.end() ? 8.0 : len(it->second, cx);
          }
          if (GET_CODE_WRITE_FC(t)) {
            AlphaCode g = controlCodeMergeMap.at(cx);
            if (compressionLevel > 2 && g == 0) {
              b += 5;
            } else {
              auto it = mergedFrequencyCodes.find(g);
              b += it == mergedFrequencyCodes.end() ? 8.0 : len(it->second, GET_CODE_WRITE_FX(t));
            }
          }
          if (GET_CODE_WRITE_VC(t)) b += len(volumeCodes, GET_CODE_WRITE_VX(t));
          break;
        }
        case CODE_TYPE::SUSTAIN:
          b = len(dataCommandCodes, CODE_SUSTAIN_0) + len(durationCodes, GET_CODE_WRITE_DURATION(t));
          break;
        case CODE_TYPE::BACK:
          b = len(dataCommandCodes, CODE_BACK_0) + len(volumeCodes, GET_CODE_WRITE_VX(t));
          break;
        default:
          b = len(dataCommandCodes, CODE_BRANCH_POINT);
          break;
      }
      tokBits[k] = b;
    }
    cmdG = len(dataCommandCodes, CODE_TAKE_DATA_JUMP);
    cmdB = len(dataCommandCodes, CODE_BRANCH_POINT);
    trkD = len(trackCommandCodes, CODE_TAKE_DATA_JUMP);
    trkK = len(trackCommandCodes, CODE_SKIP);
    trkRL = len(trackCommandCodes, CODE_RETURN_LAST);
    trkRF = returnFF ? len(trackCommandCodes, CODE_RETURN_FF) : 1e9;
    trkT = len(trackCommandCodes, CODE_TAKE_TRACK_JUMP);
    jtS = len(jumpTypeCodes, JUMP_POINTER_TYPE::SHORT);
    jtI = len(jumpTypeCodes, JUMP_POINTER_TYPE::INDEX);
    jtL = len(jumpTypeCodes, JUMP_POINTER_TYPE::LONG);
    indexBits = addressIndexBits;
    maxEntries = 1 << jumpMapBits;
    minUses = jumpMinUses;
  };

  // the approximate size in bits of a state
  std::vector<uint64_t> ed, needEdges;
  ed.reserve(n);
  std::vector<int> skipT(n), outdeg(n), nextR(n), jf(n);
  std::vector<double> pos(n);
  std::vector<char> isIndex(n);
  std::vector<std::pair<int, int>> tj;
  std::vector<int> counts;
  std::vector<char> kindAt(n, 0);
  double kindCost[7] = {0, 0, 0, 0, 0, 0, 0};
  double cycleTarget = 0;
  // the frames: the position each channel decodes (-1: none; the loop frame: channel 1's STOP)
  struct SearchFrame {
    int pos[2];       // global positions
    long code[2];     // code index in its stream, -1: none
    size_t base0;     // first stream of the subsong
    bool loop;
    size_t stop1;
    double base;
    int kind0[2];     // boundary kinds when calibrated, and their exact cycles
    double b0[2];
  };
  std::vector<SearchFrame> frameList;
  double gap = cycleWeights.count("gap") ? cycleWeights["gap"] : 0;
  // the exact model's cycles of a frame, as applyCycleLimit counts them
  auto frameExact = [&](const SearchFrame &fr) {
    double both = gap;
    for (int channel = 0; channel < 2; channel++) {
      size_t si = fr.base0 + channel;
      long k = fr.code[channel];
      if (k < 0) {
        both += cycleWeights[channel ? "c1_idle" : "c0_idle"];
        continue;
      }
      both += cycleWeights[channel ? "c1_dec" : "c0_dec"] + opCycles(codeBoundaryOps[si][k]) + opCycles(codeOwnOps[si][k]);
      if (fr.loop && channel == 1) both += opCycles(codeBoundaryOps[si][fr.stop1]) + opCycles(codeOwnOps[si][fr.stop1]);
    }
    return both;
  };
  auto framesOver = [&]() {
    size_t over = 0;
    for (auto &fr : frameList) if (frameExact(fr) > cycleTarget) over++;
    return over;
  };
  if (cycleLimit) {
    double budget = cycleWeights["budget"];
    double margin = cycleWeights.count("margin") ? cycleWeights["margin"] : 0;
    cycleTarget = budget - margin;
    for (size_t subsong = 0; subsong < e->song.subsong.size(); subsong++) {
      size_t base = subsong * NUM_ZIP_CHANNELS;
      size_t stop1 = 0;
      std::vector<FrameCodes> frames = frameCodes(&codeSequences[base], stop1);
      for (size_t f = 0; f <= frames.size(); f++) {
        bool loop = f == frames.size();
        SearchFrame fr;
        for (int ch = 0; ch < 2; ch++) {
          long k = loop ? (ch == 1 ? (long)stop1 : -1) : frames[f].code[ch];
          fr.pos[ch] = k < 0 ? -1 : sBegin[base + ch] + (int)k;
        }
        fr.base = 0;
        fr.kind0[0] = fr.kind0[1] = -1;
        fr.code[0] = loop ? 0 : frames[f].code[0];
        fr.code[1] = loop ? 0 : frames[f].code[1];
        fr.base0 = base;
        fr.loop = loop;
        fr.stop1 = stop1;
        frameList.push_back(fr);
      }
    }
  }
  auto eval = [&](const std::vector<int> &x) {
    ed.clear();
    for (size_t si = 0; si < numStreams; si++) {
      int nr = -1;
      for (int k = sEnd[si]; k-- > sBegin[si]; ) {
        if (x[k] == k) { nextR[k] = nr; nr = k; }
      }
      for (int k = sBegin[si] + 1; k < sEnd[si]; k++) ed.push_back((uint64_t)x[k - 1] << 32 | (uint32_t)x[k]);
    }
    std::sort(ed.begin(), ed.end());
    for (int k = 0; k < n; k++) { skipT[k] = -1; outdeg[k] = 0; jf[k] = 0; isIndex[k] = 0; }
    for (size_t a = 0; a < ed.size(); ) {
      int k = ed[a] >> 32, best = 0;
      size_t b = a;
      while (b < ed.size() && (int)(ed[b] >> 32) == k) {
        size_t e = b;
        while (e < ed.size() && ed[e] == ed[b]) e++;
        int to = (int)(uint32_t)ed[b];
        outdeg[k]++;
        if (to != nextR[k] && (int)(e - b) > best) { best = e - b; skipT[k] = to; }
        b = e;
      }
      a = b;
    }
    if (searchSkip) {
      // finding 10, as labelCopyMap does it: the pointer goes where returns do not already reach
      needEdges.clear();
      for (size_t si = 0; si < numStreams; si++) {
        int last = -1, mx = -1;
        for (int k = sBegin[si]; k + 1 < sEnd[si]; k++) {
          int a = x[k], to = x[k + 1];
          if (skipT[a] < 0) continue;
          if (outdeg[a] < 2) {
            last = a;
            if (a > mx) mx = a;
            continue;
          }
          if (to == nextR[a]) continue;
          bool returnable = (last >= 0 && to == nextR[last]) || (returnFF && mx >= 0 && to == nextR[mx]);
          if (!returnable) needEdges.push_back((uint64_t)a << 32 | (uint32_t)to);
          if (to == skipT[a] || !returnable) {
            last = a;
            if (a > mx) mx = a;
          }
        }
      }
      std::sort(needEdges.begin(), needEdges.end());
      for (size_t a = 0; a < needEdges.size(); ) {
        int k = needEdges[a] >> 32, best = 0, bestTo = -1;
        size_t b = a;
        while (b < needEdges.size() && (int)(needEdges[b] >> 32) == k) {
          size_t e = b;
          while (e < needEdges.size() && needEdges[e] == needEdges[b]) e++;
          if ((int)(e - b) > best) { best = e - b; bestTo = (int)(uint32_t)needEdges[b]; }
          b = e;
        }
        if (bestTo >= 0) skipT[k] = bestTo;
        a = b;
      }
    }
    double data = 0, track = 0;
    for (size_t si = 0; si < numStreams; si++) {
      double p = 0;
      for (int k = sBegin[si]; k < sEnd[si]; k++) {
        if (x[k] != k) continue;
        pos[k] = p;
        p += tokBits[k];
        if (skipT[k] >= 0) {
          p += (outdeg[k] > 1 ? cmdB : cmdG) + 12;
          jf[skipT[k]]++;
        }
      }
      data += p;
    }
    tj.clear();
    for (size_t si = 0; si < numStreams; si++) {
      int last = -1, mx = -1;
      kindAt[sBegin[si]] = 0;
      for (int k = sBegin[si]; k + 1 < sEnd[si]; k++) {
        int a = x[k], to = x[k + 1];
        kindAt[k + 1] = 0;
        if (skipT[a] < 0) continue;
        if (outdeg[a] > 1) {
          if (to == skipT[a]) {
            track += trkD;
            kindAt[k + 1] = 2;
          } else if (to == nextR[a]) {
            track += trkK;
            kindAt[k + 1] = 3;
            continue;
          } else if (last >= 0 && to == nextR[last]) {
            track += trkRL;
            kindAt[k + 1] = 4;
            continue;
          } else if (mx >= 0 && to == nextR[mx]) {
            track += trkRF;
            kindAt[k + 1] = 5;
            continue;
          } else {
            track += trkT;
            kindAt[k + 1] = 6;
            tj.push_back(std::pair<int, int>(a, to));
            jf[to]++;
          }
        } else {
          kindAt[k + 1] = 1;
        }
        last = a;
        if (a > mx) mx = a;
      }
    }
    counts.clear();
    for (int k = 0; k < n; k++) if (jf[k] >= minUses) counts.push_back(jf[k]);
    int threshold = minUses;
    if ((int)counts.size() > maxEntries) {
      std::nth_element(counts.begin(), counts.begin() + (maxEntries - 1), counts.end(), std::greater<int>());
      threshold = counts[maxEntries - 1] + 1; // ties at the edge are left out
    }
    int entries = 0;
    for (int k = 0; k < n; k++) {
      if (jf[k] >= threshold && entries < maxEntries) { isIndex[k] = 1; entries++; }
    }
    auto jc = [&](int from, int to) {
      if (isIndex[to]) return jtI + indexBits;
      return std::fabs(pos[to] - pos[from]) < 1000 ? jtS + 11 : jtL + 15;
    };
    double pointers = 0;
    for (int k = 0; k < n; k++) {
      if (x[k] == k && skipT[k] >= 0) pointers += jc(k, skipT[k]) - 12;
    }
    for (auto &t : tj) pointers += jc(t.first, t.second);
    // decode time: every frame's cycles, from the last exact model with this state's boundaries (by kind)
    double penalty = 0;
    if (cycleLimit) {
      for (auto &fr : frameList) {
        double est = fr.base;
        for (int ch = 0; ch < 2; ch++) {
          if (fr.kind0[ch] < 0) continue;
          int kind = kindAt[fr.pos[ch]];
          est += kind == fr.kind0[ch] ? fr.b0[ch] : std::max(0.0, fr.b0[ch] + kindCost[kind] - kindCost[fr.kind0[ch]]);
        }
        // about what isolating the boundary will cost, and a slope toward on time
        if (est > cycleTarget) penalty += searchLatePenalty + 0.2 * (est - cycleTarget);
      }
    }
    return data + track + pointers + 16.0 * entries + penalty;
  };
  // the frame model of x, from its exact cycle model (after an exact encoding with cycles): what each frame takes
  // without its boundaries, and what a boundary of each kind takes (the most seen)
  auto calibrate = [&](const std::vector<int> &x) {
    eval(x);
    double most[7] = {0, 0, 0, 0, 0, 0, 0}, sum[7] = {0, 0, 0, 0, 0, 0, 0}, count[7] = {0, 0, 0, 0, 0, 0, 0};
    for (auto &fr : frameList) {
      fr.base = frameExact(fr);
      for (int ch = 0; ch < 2; ch++) {
        int k = fr.pos[ch];
        fr.kind0[ch] = -1;
        if (k <= 0 || k == sBegin[strm[k]]) continue;
        size_t si = strm[k];
        double b = opCycles(codeBoundaryOps[si][k - sBegin[si]]);
        fr.base -= b;
        int kind = kindAt[k];
        fr.kind0[ch] = kind;
        fr.b0[ch] = b;
        if (b > most[kind]) most[kind] = b;
        sum[kind] += b;
        count[kind]++;
      }
    }
    for (int i = 0; i < 7; i++) kindCost[i] = count[i] > 0 ? sum[i] / count[i] : most[i];
  };

  std::mt19937 R(searchSeed);
  auto U = [&]() { return R() / 4294967296.0; };
  auto exact = [&](const std::vector<int> &x, bool withCycles) {
    toCopyMaps(x);
    return encodeFromCopyMaps(withCycles);
  };

  // start: the greedy result, as it is now
  loadSealed();
  if (!sealsHold(c, 0, n)) {
    // the greedy's protection did not hold everywhere (a frame it could not help): repair it
    repair(c);
  }
  size_t greedyBytes = exact(c, true);
  std::vector<int> greedyC = c;
  std::vector<int> bestC = c;
  size_t bestBytes = greedyBytes;
  std::vector<std::set<size_t>> greedyIso = isolatedPositions, bestIso = isolatedPositions;
  // the assembly choices go with a state (assembleSearch)
  struct Choices {
    std::map<AlphaCode, size_t> weights;
    int uses, bits;
  };
  auto choices = [&]() { return Choices{jumpTypeWeights, jumpMinUses, jumpMapBits}; };
  auto setChoices = [&](const Choices &x) {
    jumpTypeWeights = x.weights;
    jumpMinUses = x.uses;
    jumpMapBits = addressIndexBits = x.bits;
  };
  Choices greedyChoices = choices(), bestChoices = greedyChoices;
  logI("tiazip search: annealing from %d bytes, %d positions, %d sealed", greedyBytes, n, (int)std::count(sealed.begin(), sealed.end(), 1));

  // a state made on time: late frames isolate the boundary of their jump, until none is late (changes x and
  // isolatedPositions); its bytes
  size_t stored = 0;
  auto onTime = [&](std::vector<int> &x) {
    size_t bytes = exact(x, true);
    for (int it = 0; cycleLimit && it < 400; it++) {
      String report;
      size_t over = 0;
      size_t added = searchCycleLimit(report, over);
      logD("tiazip search: cycle limit %d: %d bytes; %s", it, bytes, report);
      if (added == 0) break;
      loadSealed();
      stored += repair(x);
      bytes = exact(x, true);
    }
    return bytes;
  };

  long moves = (long)searchMoves * 1000;
  std::vector<int> d(n), mem;
  for (int round = 0; round < searchRounds; round++) {
    semNow = searchSemantic && round >= searchSemanticFrom;
    bucket = semNow ? &bucketSem : &bucketExact;
    // fix the assembly choices for the round
    exact(c, cycleLimit);
    Choices roundChoices = choices();
    assembleFixed = true;
    loadCosts();
    if (cycleLimit) calibrate(c);
    double cur = eval(c);
    size_t roundBest = SIZE_MAX;
    std::vector<int> roundC = c;
    std::vector<std::set<size_t>> roundIso = isolatedPositions;
    double T0 = searchTemp, T1 = searchTempEnd;
    long accepted = 0;
    stored = 0;
    // the state's bytes once on time; the round keeps the best
    auto refresh = [&]() {
      std::vector<std::set<size_t>> saved = isolatedPositions;
      std::vector<int> x = c;
      size_t bytes = onTime(x);
      if (bytes < roundBest) {
        roundBest = bytes;
        roundC = x;
        roundIso = isolatedPositions;
      }
      isolatedPositions = saved;
      loadSealed();
      if (cycleLimit) exact(c, true);
      return bytes;
    };
    for (long m = 0; m <= moves; m++) {
      if (m % 5000 == 0) {
        size_t bytes = refresh();
        logI("tiazip search: round %d, move %d: %d bytes on time, score %d", round, m, bytes, (int)cur);
        loadCosts();
        if (cycleLimit) calibrate(c);
        cur = eval(c);
        if (m == moves) break;
      }
      double T = T0 * pow(T1 / T0, (double)m / moves);
      d = c;
      int i = R() % n;
      int si = strm[i], e = sEnd[si];
      double u = U();
      bool ok = true;
      if (u < .55) {
        // split a stretch off: store its positions, and move the copies of any already stored to a new leftmost
        int l = 1 + (int)(-log(U() + 1e-9) * (U() < .5 ? 3 : 25));
        int stop = std::min(e, i + l);
        for (int k = i; k < stop && ok; k++) {
          if (d[k] != k) { d[k] = k; continue; }
          int nr = -1;
          for (int q = k + 1; q < e; q++) {
            if (d[q] != k) continue;
            if (nr < 0) nr = q;
            if (!valid(nr, q)) { ok = false; break; }
            d[q] = nr;
          }
        }
        if (!ok) continue;
      }
      if (u > .12) {
        // share a stretch with another place
        std::vector<int> &b = *(*bucket)[i];
        if (b.size() < 2) continue;
        int j = b[R() % b.size()];
        if (i == j) continue;
        int ii = std::max(i, j), jj = std::min(i, j);
        int lim = U() < .75 ? (1 << 30) : 1 + (int)(-log(U() + 1e-9) * 12);
        bool any = false;
        for (int x = 0; x < lim && ii + x < e; x++) {
          int a = d[jj + x], q = d[ii + x];
          if (a == q) continue;
          int r = std::min(a, q), o = std::max(a, q);
          bool g = true;
          mem.clear();
          for (int k = o; k < e; k++) {
            if (d[k] != o) continue;
            if (!valid(r, k)) { g = false; break; }
            mem.push_back(k);
          }
          if (!g) break;
          for (int k : mem) d[k] = r;
          any = true;
        }
        if (!any) continue;
      }
      if (!sealsHold(d, sBegin[si], e)) continue;
      double sc = eval(d);
      if (sc <= cur || U() < exp((cur - sc) / T)) {
        cur = sc;
        c.swap(d);
        accepted++;
      }
    }
    assembleFixed = false;
    // the round's best (on time), for the next round
    c = roundC;
    isolatedPositions = roundIso;
    loadSealed();
    size_t bytes = roundBest;
    logI("tiazip search: round %d: %d moves, %d accepted, best %d bytes on time", round, moves, accepted, bytes);
    if (bytes < bestBytes) {
      bestBytes = bytes;
      bestC = c;
      bestIso = isolatedPositions;
      bestChoices = roundChoices;
    }
  }
  // the final encoding, with every assembly choice tried again: the best state, or the greedy one
  if (bestBytes >= greedyBytes) {
    bestC = greedyC;
    bestIso = greedyIso;
    bestChoices = greedyChoices;
  }
  // with its own choices, then with every choice tried again; the smaller
  std::vector<int> x = bestC;
  isolatedPositions = bestIso;
  loadSealed();
  assembleFixed = false;
  size_t again = onTime(x);
  std::vector<std::set<size_t>> againIso = isolatedPositions;
  size_t bytes = again;
  if (again > bestBytes) {
    setChoices(bestChoices);
    assembleFixed = true;
    isolatedPositions = bestIso;
    loadSealed();
    x = bestC;
    bytes = onTime(x);
    assembleFixed = false;
  }
  logI("tiazip search: %d bytes (greedy %d, best %d, its choices tried again %d)", bytes, greedyBytes, bestBytes, again);
}

// plan 3: the whole search
void DivExportTIAZip::searchEncode() {
  auto t0 = std::chrono::steady_clock::now();
  tiaZipQuiet = true;
  std::vector<AlphaCode> alphabet;
  std::map<AlphaCode, AlphaChar> index;
  std::map<AlphaChar, size_t> alphaCharWeights;
  // finding 7: the hold length, by size
  std::vector<int> holds = {maxSustain};
  if (searchSustain) {
    for (int h : {16, 24, 32, 48, 64, 96, 127}) {
      if (h != maxSustain) holds.push_back(h);
    }
  }
  int bestHold = maxSustain;
  size_t best = SIZE_MAX;
  // finding 10 is a choice: the labels with or without it
  bool skipOn = searchSkip;
  searchSkip = false;
  // finding 2 is a choice too: the greedy with the longest overlapping matches, or with the suffix tree's
  std::vector<bool> matchers = {false};
  if (searchPrior) matchers = {true, false};
  bool bestMatcher = matchers[0];
  for (int h : holds) {
    maxSustain = h;
    buildCodeSequences(alphabet, index, alphaCharWeights);
    for (bool m : matchers) {
      overlapMatches = m;
      size_t bytes = searchGreedy(alphabet, index, alphaCharWeights);
      logI("tiazip search: holds up to %d, %s matches: greedy %d bytes", h, m ? "overlapping" : "tree", bytes);
      if (bytes < best) {
        best = bytes;
        bestHold = h;
        bestMatcher = m;
      }
    }
  }
  maxSustain = bestHold;
  overlapMatches = bestMatcher;
  // finding 11: volume slides only for runs of this many steps or more (1: every run, as by default)
  int bestSlides = 1;
  if (searchSlides) {
    for (int steps : {2, 3, 4, 6, 1000}) {
      slideMinSteps = steps;
      buildCodeSequences(alphabet, index, alphaCharWeights);
      size_t bytes = searchGreedy(alphabet, index, alphaCharWeights);
      logI("tiazip search: slides of %d steps or more: greedy %d bytes", steps, bytes);
      if (bytes < best) {
        best = bytes;
        bestSlides = steps;
      }
    }
  }
  slideMinSteps = bestSlides;
  buildCodeSequences(alphabet, index, alphaCharWeights);
  if (skipOn) {
    searchSkip = true;
    size_t bytes = searchGreedy(alphabet, index, alphaCharWeights);
    logI("tiazip search: branch pointers by need: greedy %d bytes", bytes);
    searchSkip = bytes < best;
  }
  searchGreedy(alphabet, index, alphaCharWeights);
  // the greedy's protected codes, as sealed positions
  // (only those that are stored, and that hold: a frame the greedy could not help has one that does not)
  sealedPositions.assign(codeSequences.size(), std::set<size_t>());
  isolatedPositions.assign(codeSequences.size(), std::set<size_t>());
  for (size_t si = 0; si < codeSequences.size(); si++) {
    const std::vector<size_t> &cm = copyMaps[si];
    for (size_t p : protectedCodes[si]) {
      if (cm[p] != p) continue;
      bool holds = true;
      for (size_t j = 0; j < cm.size() && holds; j++) {
        if (cm[j] == p && (j + 1 >= cm.size() || cm[j + 1] != p + 1)) holds = false;
      }
      if (holds) sealedPositions[si].insert(p);
    }
  }
  if (searchAnneal) {
    annealCopyMaps();
  }
  tiaZipQuiet = false;
  double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  logI("tiazip search: holds up to %d, slides of %d steps or more, %s matches, branch pointers %s, jump table %d bits (%d uses or more), %d bytes, %.1f seconds", maxSustain, slideMinSteps, overlapMatches ? "overlapping" : "tree", searchSkip ? "by need" : "by frequency", jumpMapBits, jumpMinUses, totalBytes(), seconds);
}

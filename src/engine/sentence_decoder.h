#pragma once
#include "ime_common.h"

class PinyinEngine;

// Whole-sentence conversion: word-frequency DP over the complete pinyin input.
// Only used when no exact whole-input word exists and >= 4 syllables are typed,
// and at most 2 single-character words end up in the segmentation; otherwise empty.
// Kept in its own module so the segmentation policy can evolve independently of Query().
std::wstring BuildSentenceCandidate(const PinyinEngine& engine, const std::wstring& input);

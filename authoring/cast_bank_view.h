#pragma once
#include <opxy/file_bank.hpp>
#include "cast_bank.h"
namespace troupe {
// Host checks retain the authored bank. The native file view starts inactive;
// the SDK admits audio readers only after exact, audio-local preparation.
OPXY_FILE_BANK_VIEW(cast_bank_view,cast_words,162401);
inline opxy::i32 resident_cast_sample(unsigned table,unsigned sample){
    const unsigned bit=(table*256+sample)*14,at=bit>>5,shift=bit&31;
    opxy::u32 value=cast_bank_view[at]>>shift;
    if(shift>18)value|=cast_bank_view[at+1]<<(32-shift);
    value&=16383;
    return static_cast<opxy::i32>(value&8191)-static_cast<opxy::i32>(value&8192);
}
}

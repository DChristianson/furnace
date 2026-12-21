; tiazip 2b: the tiazip 2 player (branch pointers) with one more data command, BACK.
; BACK swaps the current note (control, frequency) with the one before it, then reads a volume
; like a write. Every write of control or frequency first copies the current note to the previous one.
; Used when Furnace exports with --romconf back=true.

    MAC AUDIO_VARS

audio_track           ds 1

audio_data_stream_idx ds 1
audio_span_stream_idx ds 1

audio_stream_ptr
audio_stream_lo
audio_stream_hi = . + 1
audio_data_0_ptr      ds 2 ; channel 0 data stream
audio_data_1_ptr      ds 2 ; channel 1 data stream
audio_span_0_ptr      ds 2 ; channel 0 span stream
audio_span_1_ptr      ds 2 ; channel 1 span stream

; audio_restart_track zeroes the 16 bytes from audio_stream_buf, and nothing else: the four stream bit
; buffers, the two timers, the high bytes of the two furthest-return pointers (0 is below any stream
; position, so the first jump of a pass always saves its own) and the channel state the encoder codes the
; first notes against. Arrays indexed by channel (x = 0, 2) have a stride of 2, so they interleave.
audio_stream_buf
audio_data_0_buf      ds 1 ; channel 0 data stream
audio_timer
audio_timer_0         ds 1
audio_data_1_buf      ds 1 ; channel 1 data stream
audio_timer_1         ds 1
audio_span_0_buf      ds 1 ; channel 0 span stream
audio_data_ff_hi
audio_data_0_ff_hi    ds 1 ; furthest position where we took a jump in the data stream
audio_span_1_buf      ds 1 ; channel 1 span stream
audio_data_1_ff_hi    ds 1

audio_channel_cx
audio_channel_cx_0    ds 1
audio_channel_fx
audio_channel_fx_0    ds 1
audio_channel_cx_1    ds 1
audio_channel_fx_1    ds 1
audio_channel_dv
audio_channel_dv_0    ds 1
audio_channel_vx
audio_channel_vx_0    ds 1
audio_channel_dv_1    ds 1
audio_channel_vx_1    ds 1

; not reset: each pass writes these before it reads them (the encoder puts no return before the first jump)
audio_data_last_ptr
audio_data_last_lo
audio_data_last_hi = . + 1
audio_data_0_last_ptr ds 2 ; position where we took last jump in data stream
audio_data_1_last_ptr ds 2 ;
audio_data_ff_lo
audio_data_0_ff_lo    ds 1
audio_data_ff_buf
audio_data_0_ff_buf   ds 1
audio_data_1_ff_lo    ds 1
audio_data_1_ff_buf   ds 1
audio_data_last_buf
audio_data_0_last_buf ds 1 ; last jump buffer state
audio_stream_skip     ds 1
audio_data_1_last_buf ds 1
audio_stream_next_addr_lo ds 1
audio_stream_next_addr_hi ds 1
audio_stream_next_addr_buf ds 1
command_ptr
command_ptr_lo
symbol                ds 1
command_ptr_hi        ds 1 ; set once, by audio_play_track
audio_channel_pcx                ; previous note, laid out like audio_channel_cx: the encoder uses BACK
audio_channel_pcx_0   ds 1       ; only after two notes of a pass, so a pass writes both before BACK reads them
audio_channel_pfx
audio_channel_pfx_0   ds 1
audio_channel_pcx_1   ds 1
audio_channel_pfx_1   ds 1

    ENDM

    IFNCONST audio_cx
audio_cx = AUDC0
audio_fx = AUDF0 
audio_vx = AUDV0 
    ENDIF

    MAC AUDIO_CONTROLS
audio_inc_track
            ldy audio_track
            iny
            cpy #AUDIO_NUM_TRACKS
            bne _audio_track_save
            ldy #0
            beq _audio_track_save ; always true but cheaper than jump
audio_dec_track
            ldy audio_track
            dey
            bpl _audio_track_save
            ldy #(AUDIO_NUM_TRACKS - 1)
_audio_track_save
            sty audio_track
            rts
audio_play_track
            lda #>CODE_WRITE_REGISTERS_111 ; the command handlers' page, for jmp (command_ptr)
            sta command_ptr_hi
            lda #0
            sta audio_vx
            sta audio_vx+1
audio_restart_track
            ; the loop (CODE_STOP) comes here too: reset the decoder state the encoder relies on, so every pass
            ; plays like the first. One loop copies the track's stream pointers from AUDIO_TRACKS (8 bytes a
            ; track, in reverse order) and zeroes the 16 bytes from audio_stream_buf.
    IF AUDIO_NUM_TRACKS = 1
            ldy #0
    ELSE
            lda audio_track
            asl
            asl
            asl
            tay
    ENDIF
            ldx #7
_audio_restart_loop
            lda AUDIO_TRACKS,y
            sta audio_stream_ptr,x
            lda #0
            sta audio_stream_buf,x
            sta audio_stream_buf+8,x
            iny
            dex
            bpl _audio_restart_loop
            rts
    ENDM

    MAC AUDIO_DECODE

    IFNCONST AUDIO_JUMP_INDEX_BITS
AUDIO_JUMP_INDEX_BITS = 5          ; the encoder's jumpMapBits, 1 to 8 (Track_data.asm sets it)
    ENDIF
ADDRESS_INDEX_BITS = AUDIO_JUMP_INDEX_BITS
ADDRESS_BITS_HI = 4
ADDRESS_BITS_LO = 8
ADDRESS_BITS_BUF = 3
ADDRESS_BITS = 15

; --- Bit reading ---
CODE_WRITE_REGISTERS_111:
            lda audio_channel_cx,x
            sta audio_channel_pcx,x
            audio_decode_control_MACRO
            sta audio_channel_cx,x
            jsr audio_decode_frequency_inner
            bpl CODE_WRITE_REGISTERS_001 ; always true: frequencies are under 32
CODE_WRITE_REGISTERS_011:
            jsr audio_decode_frequency
CODE_WRITE_REGISTERS_001:
            audio_decode_volume_MACRO
            bmi CODE_VELOCITY ; BUGBUG: safe?
            sta audio_channel_vx,x
            lda #0
CODE_VELOCITY
            sta audio_channel_dv,x
            clc
            adc audio_channel_vx,x
            and #0x0f
            sta audio_channel_vx,x
            jmp _audio_update_next_channel 
CODE_WRITE_REGISTERS_010:
            jsr audio_decode_frequency
            jmp _audio_update_vx ; BUGBUG space?
CODE_BACK:
            lda audio_channel_cx,x
            ldy audio_channel_pcx,x
            sta audio_channel_pcx,x
            sty audio_channel_cx,x
            lda audio_channel_fx,x
            ldy audio_channel_pfx,x
            sta audio_channel_pfx,x
            sty audio_channel_fx,x
            bpl CODE_WRITE_REGISTERS_001 ; always true: frequencies are under 32
CODE_SUSTAIN:
            audio_decode_duration_MACRO
            sta audio_timer,x
_audio_update_vx
            lda audio_channel_dv,x
            jmp CODE_VELOCITY
CODE_BRANCH_POINT:
            ldx audio_span_stream_idx
            audio_decode_span_MACRO
            ldx audio_data_stream_idx
            sta command_ptr_lo
            jmp (command_ptr)
CODE_STOP:
            ; end of the song: restart it and decode its first frame in this frame, both channels
            jsr audio_restart_track
            jmp audio_update
CODE_RETURN_FF:
            ;ldx audio_data_stream_idx
            lda audio_data_ff_lo,x
            sta audio_stream_lo,x
            lda audio_data_ff_hi,x
            sta audio_stream_hi,x
            lda audio_data_ff_buf,x
            jmp _audio_return_return
CODE_RETURN_LAST:
            ;ldx audio_data_stream_idx
            lda audio_data_last_lo,x
            sta audio_stream_lo,x
            lda audio_data_last_hi,x
            sta audio_stream_hi,x
            lda audio_data_last_buf,x
_audio_return_return
            sta audio_stream_buf,x
            ; intentional fallthrough
CODE_SKIP:  
            lda #1
            bpl _audio_stream_save_skip_jsr ; should be true
CODE_TAKE_TRACK_JUMP:
            jsr audio_data_stream_save_return
            ldx audio_span_stream_idx
            bpl _audio_stream_read_skip_jsr ; should be true

CODE_TAKE_DATA_JUMP:
            ;ldx audio_data_stream_idx
            jsr audio_data_stream_save_return
_audio_stream_read_skip_jsr
            lda #0
_audio_stream_save_skip_jsr
            sta audio_stream_skip
            ; jump to a location on the data stream
            ; 15 bits of address coords on stack
            ;  hhhhlll lllllsss - h = high bits, l = low bits, s = shift
            ldy #audio_decode_jump_FIRST_VALUES
            jsr audio_stream_read_symbol
            sta command_ptr_lo
            lda audio_stream_buf,x
            jmp (command_ptr)
CODE_JUMP_LONG:
            ldy #%11101111
            jsr read_symbol_y
            byte $2c
CODE_JUMP_SHORT:
            ldy #%00000000
_audio_stream_read_short
            sty audio_stream_next_addr_hi
            ldy #%11111110
            jsr read_symbol_y
            sty audio_stream_next_addr_lo
            ldy #%11000000
            jsr read_symbol_y
            sta audio_stream_buf,x          ; store stream buf in case we are doing a track jump
            sty audio_stream_next_addr_buf
            bpl _audio_stream_read_return ; should be positive
CODE_JUMP_INDEX:
            ldy #[$FF << [9 - ADDRESS_INDEX_BITS]] & $FF ; reads ADDRESS_INDEX_BITS bits
            jsr read_symbol_y
            sta audio_stream_buf,x
            lda AUDIO_JUMP_TABLE_LO_START,y
            sta audio_stream_next_addr_lo
            lda AUDIO_JUMP_TABLE_HI_START,y
            ora #$f0
            sta audio_stream_next_addr_hi
            lda AUDIO_JUMP_TABLE_HI_START,y
            lsr
            lsr
            lsr
            lsr
            sta audio_stream_next_addr_buf
_audio_stream_read_return
            ldx audio_data_stream_idx
            lda audio_stream_skip
            bne _audio_skip_return
            ldy audio_stream_next_addr_hi
            bne _audio_jump_long
            lda audio_stream_next_addr_lo
            bpl _audio_jump_short
            dey ; y already 0
_audio_jump_short
            clc
            adc audio_stream_lo,x
            sta audio_stream_lo,x
            tya
            adc audio_stream_hi,x
            sta audio_stream_hi,x
            bmi _audio_jump_shift ; should always be true
_audio_jump_long
            sty audio_stream_hi,x
            lda audio_stream_next_addr_lo
            sta audio_stream_lo,x
_audio_jump_shift
            ldy audio_stream_next_addr_buf
            lda (audio_stream_ptr,x)
            sec
            ror
            dey
            bmi _audio_end_shift_loop
_audio_do_shift_loop
            lsr
            dey
            bpl _audio_do_shift_loop
_audio_end_shift_loop
_audio_skip_shift
            sta audio_stream_buf,x
_audio_skip_return
            jmp _audio_update_next_command
    ENDM

  MAC AUDIO_UPDATE
audio_update
            ldx #2
_audio_update_loopback:
            stx audio_data_stream_idx
            txa
            clc
            adc #4
            sta audio_span_stream_idx
            dec audio_timer,x
            bpl _audio_update_next_channel
            inc audio_timer,x ; safety
_audio_update_next_command
            audio_decode_command_MACRO
            sta command_ptr_lo
            jmp (command_ptr)
_audio_update_next_channel
            txa
            lsr
            tay
            lda audio_channel_vx,x
            sta audio_vx,y
            lda audio_channel_cx,x
            sta audio_cx,y
            lda audio_channel_fx,x
            sta audio_fx,y
            dex
            dex
            bpl _audio_update_loopback
            rts


audio_decode_frequency
            lda audio_channel_cx,x
            sta audio_channel_pcx,x
audio_decode_frequency_inner
            lda audio_channel_fx,x
            sta audio_channel_pfx,x
            audio_decode_frequency_MACRO
            sta audio_channel_fx,x
            rts

; --- Canonical Huffman Decoder ---

_symbol_read_next_bit_shift
            iny
            ror ; should restore value
            cmp CODEBOOK_LENGTHS,y
            bcs _symbol_read_next_bit
            iny
            byte $2c
audio_stream_read_symbol:
            lda #1
_symbol_read_next_bit
            READ_BIT_SAVE_ACC
            rol 
            cmp CODEBOOK_FIRST_VALUES,y
            bcc _symbol_read_next_bit
            asl
            bcs _symbol_read_symbol
            cmp CODEBOOK_FIRST_VALUES+1,y
            bcs _symbol_read_next_bit_shift
_symbol_read_symbol
            ror  ; should restore value and clear carry
            adc CODEBOOK_LENGTHS,y
            sec
            sbc CODEBOOK_FIRST_VALUES,y
            tay
            lda CODEBOOK_CODES,y
            rts

audio_data_stream_save_return
            ;ldx audio_data_stream_idx already set
            lda audio_stream_buf,x
            sta audio_data_last_buf,x
            cmp audio_data_ff_buf,x ; BUGBUG: three byte comparison trick (correct? ff is lo)
            lda audio_stream_lo,x
            sta audio_data_last_lo,x 
            sbc audio_data_ff_lo,x
            lda audio_stream_hi,x
            sta audio_data_last_hi,x
            sbc audio_data_ff_hi,x
            bcc _audio_stream_save_return
            lda audio_data_last_buf,x
            sta audio_data_ff_buf,x
            lda audio_data_last_lo,x
            sta audio_data_ff_lo,x
            lda audio_data_last_hi,x
            sta audio_data_ff_hi,x
_audio_stream_save_return
            rts

read_symbol_y
            sty symbol
_audio_stream_read_symbol_idx
            READ_BIT_NO_SAVE_BUF
            rol symbol
            bcs _audio_stream_read_symbol_idx
            ldy symbol
            rts

    ENDM

    MAC READ_BIT_SAVE_ACC
            ; read one data bit from audio stream
            ; uses a sentinel bit and a few tricks picked up from
            ; http://forum.6502.org/viewtopic.php?f=2&t=4642    
            lsr audio_stream_buf,x
            bne ._audio_read_bit_end
            inc audio_stream_lo,x
            bne ._audio_read_bit_same_page
            inc audio_stream_hi,x
._audio_read_bit_same_page
            pha
            lda (audio_stream_ptr,x)
            sec ; set sentinel bit
            ror
            sta audio_stream_buf,x
            pla
._audio_read_bit_end
    ENDM

    MAC READ_BIT_NO_SAVE_BUF
            ; read one data bit from audio stream
            ; uses a sentinel bit and a few tricks picked up from
            ; http://forum.6502.org/viewtopic.php?f=2&t=4642    
            lsr 
            bne ._audio_read_bit_end    ; SPEED: takes way too many lines long when we inc twice
            inc audio_stream_lo,x
            bne ._audio_read_bit_same_page
            inc audio_stream_hi,x
._audio_read_bit_same_page
            lda (audio_stream_ptr,x)
            sec ; set sentinel bit
            ror
._audio_read_bit_end
    ENDM


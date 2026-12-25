; Clawd Catch, a game for the NES. Left and right: catch the falling cookies. Three misses and it is over. Start: again.
z_ptr = $00
z_nmi = $02
z_pad = $03
z_x = $04
z_cx = $05
z_cy = $06
z_seed = $07
z_s1 = $08
z_s10 = $09
z_miss = $0A
z_spd = $0B
z_over = $0C
z_old = $0D
z_anim = $0E
oam = $0200
.org $C000
reset: sei
 cld
 ldx #$40
 stx $4017
 ldx #$FF
 txs
 inx
 stx $2000
 stx $2001
 stx $4010
w1: bit $2002
 bpl w1
 lda #0
clr: sta $00,x
 sta $0300,x
 lda #$FE
 sta $0200,x
 lda #0
 inx
 bne clr
w2: bit $2002
 bpl w2
 lda #$3F
 sta $2006
 lda #0
 sta $2006
 ldx #0
pl: lda pal,x
 sta $2007
 inx
 cpx #32
 bne pl
; the background: sky, stars, ground
 lda #$20
 sta $2006
 lda #0
 sta $2006
 ldy #26
sky: ldx #32
sk2: txa
 sta z_ptr
 tya
 asl a
 asl a
 adc z_ptr
 asl a
 adc z_ptr
 and #$1F
 cmp #7
 beq star
 lda #0
 beq skp
star: lda #1
skp: sta $2007
 dex
 bne sk2
 dey
 bne sky
 ldx #32
gr1: lda #2
 sta $2007
 dex
 bne gr1
 ldx #96
gr2: lda #3
 sta $2007
 dex
 bne gr2
 ldx #64
 lda #0
at: cpx #17
 bcs at2
 lda #$55
at2: sta $2007
 dex
 bne at
 lda #$20
 sta $2006
 lda #$4A
 sta $2006
 ldx #0
tt: lda title,x
 beq ttd
 sta $2007
 inx
 bne tt
ttd: lda #0
 sta z_over
 jsr newgame
 lda #%10000000
 sta $2000
main: lda z_nmi
 beq main
 lda #0
 sta z_nmi
 jsr pad
 lda z_over
 beq play
 lda z_pad
 and #$10
 beq main
 jsr newgame
 jmp main
play: inc z_anim
 lda z_pad
 and #$02
 beq nol
 lda z_x
 cmp #10
 bcc nol
 sec
 sbc #3
 sta z_x
nol: lda z_pad
 and #$01
 beq nor
 lda z_x
 cmp #214
 bcs nor
 clc
 adc #3
 sta z_x
nor: lda z_cy
 clc
 adc z_spd
 sta z_cy
 cmp #184
 bcc draw
 cmp #204
 bcs missed
 lda z_cx
 clc
 adc #8
 sec
 sbc z_x
 bcc draw
 cmp #40
 bcs draw
 inc z_s1
 lda z_s1
 cmp #10
 bne sp
 lda #0
 sta z_s1
 inc z_s10
 lda z_spd
 cmp #5
 bcs sp
 inc z_spd
sp: jsr cookie
 lda #%10011111
 sta $4000
 lda #$70
 sta $4002
 lda #$08
 sta $4003
 jmp draw
missed: jsr cookie
 lda #%10011111
 sta $4000
 lda #$F0
 sta $4002
 lda #$0B
 sta $4003
 inc z_miss
 lda z_miss
 cmp #3
 bcc draw
 lda #1
 sta z_over
draw: ldx #0
 ldy #0
dr: lda shape,y
 clc
 adc #190
 sta oam,x
 lda shape+1,y
 sta oam+1,x
 lda #0
 sta oam+2,x
 lda shape+2,y
 clc
 adc z_x
 sta oam+3,x
 inx
 inx
 inx
 inx
 iny
 iny
 iny
 cpy #24
 bne dr
 lda z_cy
 sta oam,x
 lda #$18
 sta oam+1,x
 lda #1
 sta oam+2,x
 lda z_cx
 sta oam+3,x
 jmp main
newgame: lda #112
 sta z_x
 lda #0
 sta z_s1
 sta z_s10
 sta z_miss
 sta z_over
 lda #2
 sta z_spd
 lda #$A7
 sta z_seed
 lda #%00000011
 sta $4015
cookie: lda z_seed
 asl a
 bcc ck1
 eor #$1D
ck1: eor z_x
 bne ck2
 lda #$5B
ck2: sta z_seed
 cmp #232
 bcc ck3
 lsr a
ck3: clc
 adc #8
 sta z_cx
 lda #24
 sta z_cy
 rts
pad: lda #1
 sta $4016
 lda #0
 sta $4016
 ldx #8
pd: lda $4016
 lsr a
 rol z_pad
 dex
 bne pd
 rts
nmi: pha
 txa
 pha
 lda #>oam
 sta $4014
 lda #$20
 sta $2006
 lda #$62
 sta $2006
 lda z_s10
 clc
 adc #$30
 sta $2007
 lda z_s1
 clc
 adc #$30
 sta $2007
 lda #$20
 sta $2006
 lda #$7B
 sta $2006
 ldx #0
hr: lda #4
 cpx z_miss
 bcs hr2
 lda #0
hr2: sta $2007
 inx
 cpx #3
 bne hr
 lda #$21
 sta $2006
 lda #$CB
 sta $2006
 ldx #0
ov: lda z_over
 beq ovb
 lda over,x
 jmp ov2
ovb: lda #0
ov2: sta $2007
 inx
 cpx #9
 bne ov
 lda #0
 sta $2005
 sta $2005
 lda #%10000000
 sta $2000
 lda #%00011110
 sta $2001
 inc z_nmi
 pla
 tax
 pla
irq: rti
pal: .db $0F,$30,$27,$16, $0F,$1A,$2A,$0A, $0F,$30,$27,$16, $0F,$30,$27,$16
 .db $0F,$16,$0F,$30, $0F,$27,$17,$37, $0F,$16,$0F,$30, $0F,$16,$0F,$30
shape: .db 0,$10,0, 0,$11,8, 0,$12,16, 0,$13,24, 8,$14,0, 8,$15,8, 8,$16,16, 8,$17,24
title: .text "CLAWD CATCH"
 .db 0
over: .text "GAME OVER"
.fill $3FFA,$FF
.dw nmi, reset, irq

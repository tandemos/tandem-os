; Clawd Spin, for the Super Nintendo: Mode 7. Left and right turn, up and down go nearer and further, A and B move.
z_a = $00
z_z = $02
z_pad = $04
z_x = $06
z_y = $08
z_t = $0A
z_i = $0C
.org $8000
reset: sei
 clc
 xce
 rep #$30
.m16
.x16
 ldx #$1FFF
 txs
 lda #0
 tcd
 sep #$20
.m8
 lda #$8F
 sta $2100
 stz $4200
 ldx #$2101
z1: stz $00,x
 stz $00,x
 inx
 cpx #$2134
 bne z1
 lda #7
 sta $2105
 lda #1
 sta $212C
 stz $2121
 ldx #0
cg: lda pal,x
 sta $2122
 inx
 cpx #32
 bne cg
; tiles: number n is 64 pixels of colour n (the high bytes)
 lda #$80
 sta $2115
 ldx #0
 stx $2116
 ldy #0
ti: tya
 rep #$20
.m16
 and #$FFC0
 lsr a
 lsr a
 lsr a
 lsr a
 lsr a
 lsr a
 sep #$20
.m8
 sta $2119
 iny
 cpy #1024
 bne ti
; the map: Clawd, 16 by 16, over and over (the low bytes)
 stz $2115
 ldx #0
 stx $2116
 ldy #0
mp: rep #$20
.m16
 tya
 and #15
 sta z_t
 tya
 lsr a
 lsr a
 lsr a
 and #$00F0
 ora z_t
 tax
 sep #$20
.m8
 lda clawd,x
 sta $2118
 iny
 cpy #16384
 bne mp
 ldx #0
 stx z_a
 stx z_z
 stx z_x
 stx z_y
 lda #$81
 sta $4200
 lda #$0F
 sta $2100
main: wai
 jmp main
nmi: rep #$30
.m16
 pha
 phx
 phy
 lda z_a
 and #$00FF
 asl a
 asl a
 sta z_i
 lda z_z
 and #3
 xba
 asl a
 asl a
 clc
 adc z_i
 tax
 sep #$20
.m8
 lda table,x
 sta $211B
 lda table+1,x
 sta $211B
 lda table+2,x
 sta $211C
 lda table+3,x
 sta $211C
 rep #$20
.m16
 lda table+2,x
 eor #$FFFF
 inc a
 sta z_t
 sep #$20
.m8
 lda z_t
 sta $211D
 lda z_t+1
 sta $211D
 lda table,x
 sta $211E
 lda table+1,x
 sta $211E
 rep #$20
.m16
 lda z_x
 clc
 adc #128
 sta z_t
 sep #$20
.m8
 lda z_x
 sta $210D
 lda z_x+1
 sta $210D
 lda z_t
 sta $211F
 lda z_t+1
 sta $211F
 rep #$20
.m16
 lda z_y
 clc
 adc #112
 sta z_t
 sep #$20
.m8
 lda z_y
 sta $210E
 lda z_y+1
 sta $210E
 lda z_t
 sta $2120
 lda z_t+1
 sta $2120
pw: lda $4212
 and #1
 bne pw
 rep #$20
.m16
 lda $4218
 sta z_pad
 inc z_a
 bit #$0200
 beq n1
 dec z_a
 dec z_a
 dec z_a
n1: lda z_pad
 bit #$0100
 beq n2
 inc z_a
 inc z_a
n2: lda z_pad
 bit #$0800
 beq n3
 lda #1
 sta z_z
n3: lda z_pad
 bit #$0400
 beq n4
 lda #2
 sta z_z
n4: lda z_pad
 bit #$0080
 beq n5
 lda z_x
 inc a
 inc a
 and #$03FF
 sta z_x
n5: lda z_pad
 bit #$8000
 beq n6
 lda z_y
 inc a
 inc a
 and #$03FF
 sta z_y
n6: sep #$20
.m8
 lda $4210
 rep #$30
.m16
 ply
 plx
 pla
irq: rti

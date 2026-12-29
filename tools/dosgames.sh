#!/bin/bash
# Gets the DOS games that come with Tandem from FreeDOS, all free software, into dos/games. Their sources and licences go to dos/sources, to be given out with every release.
set -euo pipefail; cd "$(dirname "$0")/.."; B=https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/latest; mkdir -p dos/games dos/sources build/dosget
get() { [ -f dos/sources/$1.zip ] || curl -fsSL -o dos/sources/$1.zip $B/$2/$1.zip; rm -rf build/dosget/$1; mkdir -p build/dosget/$1; unzip -qo dos/sources/$1.zip -d build/dosget/$1; }
for f in boom freedoom vitetris flpybird psrinvad blkdrop zmiy; do get $f games & done; get freecom base & wait
G=dos/games; rm -rf $G; mkdir -p $G/{DOOM,TETRIS,FLAPPY,INVADERS,BLOCKS,SNAKE,SHELL}; X=build/dosget
cp $X/freedoom/GAMES/FREEDOOM/PHASE1/DOOM.WAD $G/DOOM/; cp $X/boom/GAMES/BOOM/{BOOM.EXE,BOOM.CFG,TRANMAP.DAT,COPYING,CWSDPMI.EXE} $G/DOOM/
sed -i.bak -E $'s/^(key_use +)[0-9]+/\\132/; s/^(use_mouse +)[0-9]+/\\10/' $G/DOOM/BOOM.CFG; rm $G/DOOM/BOOM.CFG.bak                      # the space bar opens doors; no mouse, because its pointer belongs to Tandem
cp $X/vitetris/GAMES/VITETRIS/{TETRIS.EXE,CWSDPMI.EXE} $G/TETRIS/; cp $X/flpybird/GAMES/FLPYBIRD/FLPYBIRD.COM $G/FLAPPY/; cp $X/psrinvad/GAMES/PSRINVAD/INVADERS.* $G/INVADERS/; cp -R $X/blkdrop/GAMES/BLKDROP/ $G/BLOCKS/; cp -R $X/zmiy/GAMES/ZMIY/ $G/SNAKE/; cp $X/freecom/BIN/COMMAND.COM $G/SHELL/
rm -rf $X; du -sh $G/*

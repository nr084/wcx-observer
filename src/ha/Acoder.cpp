/***********************************************************************
  This file is part of HAWCX, a archiver plugin for Windows Commander.
  Copyright (C) 1999 Sergey Zharsky  e-mail:zharik@usa.net
***********************************************************************/

/***********************************************************************
  This file is part of HA, a general purpose file archiver.
  Copyright (C) 1995 Harri Hirvola

  This program is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program; if not, write to the Free Software
  Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
************************************************************************
	HA arithmetic coder
***********************************************************************/



#include "HAEngine.h"

/***********************************************************************
  Bit I/O
***********************************************************************/

#define putbit(b) 	{ ppat<<=1;				\
			  if (b) ppat|=1;			\
			  if (ppat&0x100) {			\
				putbyte(ppat&0xff);		\
				ppat=(unsigned char)1;				\
			  }					\
			}


#define getbit(b) 	{ gpat<<=1;				\
			  if (!(gpat&0xff)) {			\
				gpat=getbyte();			\
				if (gpat&0x100) gpat=0x100;	\
				else {				\
					gpat<<=1;		\
					gpat|=1;		\
				}				\
			  }					\
			  b|=(gpat&0x100)>>8;			\
			}


/***********************************************************************
  Arithmetic encoding
***********************************************************************/



void HAEngine::ac_out(U16B low, U16B high, U16B tot)
{

     U32B r;

    if (!tot || h<l) throw 12;
    r=(U32B)(h-l)+1;
    h=(U16B)((r*high/tot-1)+l);
    l=(U16B)((r*low/tot)+l);
    if (!((h^l)&0x8000))
	{
		putbit(l&0x8000);
		while(s)
		{
			--s;
			putbit(~l&0x8000);
		}
		l<<=1;
		h<<=1;
		h|=1;
		while (!((h^l)&0x8000))
		{
			putbit(l&0x8000);
			l<<=1;
			h<<=1;
			h|=1;
		}
    }
    while ((l&0x4000)&&!(h&0x4000)) {
	++s;
	l<<=1;
	l&=0x7fff;
	h<<=1;
	h|=0x8001;
    }
}



void HAEngine::ac_init_encode(void)
{
    h=0xffff;
    l=s=0;
    ppat=1;
}

void HAEngine::ac_end_encode(void) {

    ++s;
    putbit(l&0x4000);
    while (s--) {
	putbit(~l&0x4000);
    }
    if (ppat==1) {
	flush();
	return;
    }
    while(!(ppat&0x100)) ppat<<=1;
    putbyte(ppat&0xff);
    flush();
}


/***********************************************************************
  Arithmetic decoding
***********************************************************************/



void HAEngine::ac_in(U16B low, U16B high, U16B tot)
{
     U32B r;

    if (!tot || h<l) throw 12;
    r=(U32B)(h-l)+1;
    h=(U16B)((r*high/tot-1)+l);
    l=(U16B)((r*low/tot)+l);
    while (!((h^l)&0x8000)) {
	l<<=1;
	h<<=1;
	h|=1;
	v<<=1;
	getbit(v);
    }
    while ((l&0x4000)&&!(h&0x4000)) {
	l<<=1;
	l&=0x7fff;
	h<<=1;
	h|=0x8001;
	v<<=1;
	v^=0x8000;
	getbit(v);
    }
}

U16B HAEngine::ac_threshold_val(U16B tot)
{
     U32B r;

    if (!tot || h<l) throw 12;
    r=(U32B)(h-l)+1;
    return (U16B)((((U32B)(v-l)+1)*tot-1)/r);
}



void HAEngine::ac_init_decode(void)
{
    h=0xffff;
    l=0;
    gpat=0;
    v=(getbyte() & 255)<<8;
    v|=0xff&getbyte();
}

// = end of file acoder.cpp =

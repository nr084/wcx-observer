/***********************************************************************
  This file is part of HAWCX, a archiver plugin for Windows Commander.
  Copyright (C) 1999 Sergey Zharsky  e-mail:zharik@usa.net
***********************************************************************
  HAEngine.h - class HAEngine declaration
***********************************************************************/

#ifndef _HAENGINE_H_
	#define _HAENGINE_H_

typedef short int S16B;
typedef unsigned short int U16B;
typedef long S32B;
typedef unsigned long U32B;

//ASC defines
#define POSCODES 31200
#define SLCODES	16
#define LLCODES 48
#define LLLEN	16
#define LLBITS	4
#define LLMASK	(LLLEN-1)
#define LENCODES (SLCODES+LLCODES*LLLEN)
#define LTCODES (SLCODES+LLCODES)
#define CTCODES 256
#define PTCODES 16
#define LTSTEP 8
#define MAXLT (750*LTSTEP)
#define CTSTEP 1
#define MAXCT (1000*CTSTEP)
#define PTSTEP 24
#define MAXPT (250*PTSTEP)
#define TTSTEP 40
#define MAXTT (150*TTSTEP)
#define TTORD 4
#define TTOMASK (TTORD-1);
#define LCUTOFF (3*LTSTEP)
#define CCUTOFF (3*CTSTEP)
#define CPLEN 8
#define LPLEN 4
#define MINLENLIM 4096

// SWDICT defines
#define MINLEN 	3	/* Minimum possible match lenght for this */
					/* implementation */

//HAIO defines
#define BLOCKLEN 	8192

#define HASH(s,l,h)	{				          \
			  h=0;                                    \
			  if (l) h=hrt[s[0]];                     \
			  if (l>1) h=hrt[(s[1]+h)&(HTLEN-1)];     \
			  if (l>2) h=hrt[(s[2]+h)&(HTLEN-1)];     \
			  if (l>3) h=hrt[(s[3]+h)&(HTLEN-1)];     \
			}

#define move_context(c) curcon[3]=curcon[2],curcon[2]=curcon[1], \
			curcon[1]=curcon[0],curcon[0]=c

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <functional>
class HAEngine {
public:
    FILE *input, *output;
    unsigned long long remaining, room, produced;
    std::function<void(int)> progress;
    U32B crc, table[256];
    bool packing;
    int padding, consumed;
    U32B run(int method, bool encode, FILE *src, FILE *dst, U32B size, U32B limit);
    ~HAEngine(){swd_cleanup(); hsc_cleanup();}
private:
    int getbyte();
    void putbyte(int);
    void flush(){}
    void update(unsigned char c){crc=table[(crc^c)&255]^(crc>>8);}
	void swd_init(U16B maxl, U16B bufl);	/* maxl=max len to be found  */
											/* bufl=dictionary buffer len */
											/* bufl+2*maxl-1<32768 !!! */
	void swd_cleanup(void);
	void swd_accept(void);
	void swd_findbest(void);
	void swd_dinit(U16B bufl);
	void swd_dpair(U16B l, U16B p);
	void swd_dchar(S16B c);

	//SWDICT data section
	U16B swd_bpos,swd_mlf;
	S16B swd_char;
	U16B cblen,binb;
	U16B bbf,bbl,inptr;
	U16B *ccnt,*ll,*cr,*best;
	unsigned char *b;
	U16B blen,iblen;

	//ACODER section
	// ACODER data
	U16B h,l,v;
	S16B s;
	S16B gpat,ppat;

	// ACODER funcs
	void ac_init_encode(void);
	void ac_end_encode(void);
	void ac_init_decode(void);
	void ac_out(U16B low, U16B high, U16B tot);
	U16B ac_threshold_val(U16B tot);
	void ac_in(U16B low, U16B high, U16B tot);

	// CPY Section
	void cpy(void);

	// ASC Section
	// ASC data
	U16B ltab[2*LTCODES];
	U16B eltab[2*LTCODES];
	U16B ptab[2*PTCODES];
	U16B ctab[2*CTCODES];
	U16B ectab[2*CTCODES];
	U16B ttab[TTORD][2];
	U16B ccnt_asc,pmax,npt;
	U16B ces;
	U16B les;
	U16B ttcon;

	// ASC function
	// helpers
	void tabinit(U16B t[], U16B tl, U16B ival);
	void tscale(U16B t[], U16B tl);
	void tupd(U16B t[], U16B tl, U16B maxt, U16B step, U16B p);
	void tzero(U16B t[], U16B tl, U16B p);
	void model_init(void);
	void pack_init(void);
	void unpack_init(void);
	void ttscale(U16B con);
	void codepair(S16B l, S16B p);
	void codechar(S16B c);

	// ASC main function
	void asc_pack(void);
	void asc_unpack(void);
	void asc_cleanup(void);

	// HSC Section
	// function helpers
	typedef unsigned char Context[4];

/* model data */
Context curcon;		      /* current context */
U16B *ht=NULL;		      /* hash table */
U16B *hp=NULL;		      /* hash list pointer array */
Context *con=NULL;	      /* context array */
unsigned char *cl=NULL;	      /* context length array */
unsigned char *cc=NULL;	      /* character counts */
U16B *ft=NULL;		      /* total frequency of context */
unsigned char *fe=NULL;	      /* frequencys under ESCTH in context */
U16B *elp=NULL;		      /* expire list previous pointer array */
U16B *eln=NULL;		      /* expire list next pointer array */
U16B elf,ell;		      /* first and last of expire list */
unsigned char *rfm=NULL;	      /* refresh counter array */
U16B *fa=NULL;		      /* frequency array */
unsigned char *fc=NULL;	      /* character for frequency array */
U16B *nb=NULL;		      /* next pointer for frequency array */
U16B fcfbl;		      /* pointer to free frequency blocks */
U16B nrel;		      /* context for frequency block release */

/* frequency mask system */
unsigned char cmask[256];      /* masked characters */
unsigned char cmstack[256];    /* stack of cmask[] entries to clear */
S16B cmsp;		      /* pointer to cmstack */

/* escape propability modifying system variables */
unsigned char nec;	      /* counter for no escape expected */
unsigned char iec[4+1];  /* initial escape counters */

/* update stack variables */
U16B usp;		      /* stack pointer */
U16B cps[4+1]; 	      /* context pointers */
U16B as[4+1];	      /* indexes to frequency array */

/* miscalneous */
S16B dropcnt;		      /* counter for context len drop */
unsigned char maxclen;	      /* current maximum length for context */
U16B hrt[16384];		      /* semi random data for hashing */
U16B hs[4+1]; 	      /* hash stack for context search */
S16B cslen;		      /* length of context to search */

    void init_model(void);
	void init_pack(void);
	void init_unpack(void);
	void release_cfblocks(void);
	U16B make_context(unsigned char conlen, S16B c);
	void el_movefront(U16B cp);
	void add_model(S16B c);
	U16B find_next(void);
	U16B find_longest(void);
	U16B adj_escape_prob(U16B esc, U16B cp);
	S16B code_first(U16B cp, S16B c);
	S16B code_rest(U16B cp, S16B c);
	void code_new(S16B c);
	S16B decode_first(U16B cp);
	S16B decode_rest(U16B cp);
	S16B decode_new(void);

	// HSC main functions
	void hsc_pack(void);
	void hsc_unpack(void);
	void hsc_cleanup(void);

	// ERROR section
	void error(int, int, ...){throw std::bad_alloc();}
};

#endif //_HAENGINE_H_

// = End of file HAEngine.h =

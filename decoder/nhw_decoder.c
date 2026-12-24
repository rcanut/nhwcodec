/***************************************************************************
****************************************************************************
*  NHW Image Codec                                                         *
*  file: nhw_decoder.c                                                     *
*  version: 0.3.0-rc1                                                      *
*  last update: $ 04182023 nhw exp $                                       *
*                                                                          *
****************************************************************************
****************************************************************************

****************************************************************************
*  remark: -simple codec                                                   *
***************************************************************************/

/* Copyright (C) 2007-2022 NHW Project
   Written by Raphael Canut - nhwcodec_at_gmail.com */
/*
   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions
   are met:

   - Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

   - Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

   - Neither the name of NHW Codec, or NHW Project, nor the names of 
   specific contributors, may be used to endorse or promote products 
   derived from this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
   OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "codec.h"

#define CLIP(x) ( (x<0) ? 0 : ((x>255) ? 255 : x) );

/* Lookup tables for the NORM conversion below. With Y an integer, (int)(Y + x + 0.5f) equals
   Y + (int)(255 + x + 0.5f) - 255 except when x + 0.5 is exactly an integer (a tie), where the
   double rounding can depend on Y; those G entries hold G_TIE and use the original formula.
   Checked against the formula for all 2^24 Y,U,V inputs: identical. */

#define G_TIE (-32768)
static int r_ofs[256], b_ofs[256];
static short g_ofs[256*256];
static unsigned char clip_tab[1024];

static int is_tie(double x)
{
	double t=x+1000.5, f=t-(int)t;
	return f<1e-6 || f>1-1e-6;
}

void init_color_tables()
{
	int i,U,V;

	for (i=0;i<1024;i++) clip_tab[i]=(i<512) ? 0 : ((i>767) ? 255 : i-512);
	for (V=-128;V<128;V++) r_ofs[V+128]=(int)(255 + 1.402*V +0.5f)-255;
	for (U=-128;U<128;U++) b_ofs[U+128]=(int)(255 +1.772*U +0.5f)-255;
	for (U=-128;U<128;U++) for (V=-128;V<128;V++)
	{
		if (is_tie(-0.34414*U -0.71414*V)) g_ofs[(U+128)*256+V+128]=G_TIE;
		else g_ofs[(U+128)*256+V+128]=(int)(255 -0.34414*U -0.71414*V +0.5f)-255;
	}
}

/* convert one decoded 512x512 YUV tile to bottom-up BGR rows in iNHW (3*4*IM_SIZE bytes) */
void convert_tile_rgb(image_buffer *im, unsigned char *iNHW, ntile *nt1)
{
	int i,j,Y,U,V,R,G,B,m,t,scan,SIZE_END,DIM_END;
	unsigned char *icolorY,*icolorU,*icolorV;
	float Y_q_setting,Y_inv;

	// here to work on Windows Vista
	icolorY=(unsigned char*)im->im_bufferY;
	icolorU=(unsigned char*)im->im_bufferU;
	icolorV=(unsigned char*)im->im_bufferV;
	
	if (nt1->tile_number==1 || nt1->tile_number==3)
	{
		G = nt1->width&511;
		
		if (G>0)
		{
			DIM_END = (G+1);
			
			if (DIM_END>(2*IM_DIM)) DIM_END = 2*IM_DIM;
		}
		else DIM_END = 2*IM_DIM;
		
		SIZE_END = 4*IM_SIZE;
	}
	else if (nt1->tile_number==2)
	{
		G = nt1->height&511;
		
		if (G>0)
		{
			SIZE_END = (G+1)*(2*IM_DIM);
			
			if (SIZE_END>(4*IM_SIZE)) SIZE_END = 4*IM_SIZE;
		}
		else SIZE_END = 4*IM_SIZE;
		
		DIM_END = 2*IM_DIM;
	}
	else
	{
		DIM_END = 2*IM_DIM;
		
		SIZE_END = 4*IM_SIZE;
	}

	if (im->setup->quality_setting>=NORM)
	{
		for (i=0,t=0;i<SIZE_END;i+=(2*IM_DIM))
		{
			for (j=0,scan=i,t=(3*i);j<DIM_END;j++,scan++,t+=3)
			{
				Y = icolorY[scan]+512;
				U = icolorU[scan];
				V = icolorV[scan];

				//Matrix  YCbCr (or YUV) to RGB, from the tables in init_color_tables
				G = g_ofs[(U<<8)+V];
				iNHW[t]=clip_tab[Y+r_ofs[V]];
				if (G!=G_TIE) iNHW[t+1]=clip_tab[Y+G];
				else
				{
					G = (int)(icolorY[scan]  -0.34414*(U-128) -0.71414*(V-128) +0.5f);
					if ((G>>8)!=0) iNHW[t+1]=( (G<0) ? 0 : 255 );
					else iNHW[t+1]=G;
				}
				iNHW[t+2]=clip_tab[Y+b_ofs[U]];
			}
		}
	}
	else if (im->setup->quality_setting==LOW1 || im->setup->quality_setting==LOW2)
	{
		if (im->setup->quality_setting==LOW1) Y_inv=1.025641; // 1/0.975
		else if (im->setup->quality_setting==LOW2) Y_inv=1.075269; // 1/0.93
		
		for (i=0,t=0;i<SIZE_END;i+=(2*IM_DIM))
		{
			for (j=0,scan=i,t=(3*i);j<DIM_END;j++,scan++,t+=3)
			{
				//Y = icolorY[i]*298;
				Y_q_setting =(float)(icolorY[scan]*Y_inv);
				U = icolorU[scan]-128;
				V = icolorV[scan]-128;

				//Matrix  YCbCr (or YUV) to RGB
				/*R = ((Y         + 409*V + R_COMP)>>8);
				G = ((Y - 100*U - 208*V + G_COMP)>>8);
				B = ((Y + 516*U         + B_COMP)>>8);*/
				R = (int)(Y_q_setting  + 1.402*V +0.5f);
				G = (int)(Y_q_setting  -0.34414*U -0.71414*V +0.5f);
				B = (int)(Y_q_setting  +1.772*U +0.5f);

				//Clip RGB Values
				if ((R>>8)!=0) iNHW[t]=( (R<0) ? 0 : 255 );
				else iNHW[t]=R;

				if ((G>>8)!=0) iNHW[t+1]=( (G<0) ? 0 : 255 );
				else iNHW[t+1]=G;

				if ((B>>8)!=0) iNHW[t+2]=( (B<0) ? 0 : 255 );
				else iNHW[t+2]=B;
			}
		}
	}
	else if (im->setup->quality_setting==LOW3)
	{
		Y_inv=1.063830; // 1/0.94
		
		for (i=0,t=0;i<SIZE_END;i+=(2*IM_DIM))
		{
			for (j=0,scan=i,t=(3*i);j<DIM_END;j++,scan++,t+=3)
			{
				//Y = icolorY[i]*298;
				Y = icolorY[scan];
				U = icolorU[scan]-128;
				V = icolorV[scan]-128;

				//Matrix  YCbCr (or YUV) to RGB
				/*R = ((Y         + 409*V + R_COMP)>>8);
				G = ((Y - 100*U - 208*V + G_COMP)>>8);
				B = ((Y + 516*U         + B_COMP)>>8);*/
				R = (int)((Y + 1.402*V)*Y_inv +0.5f);
				G = (int)((Y -0.34414*U -0.71414*V)*Y_inv +0.5f);
				B = (int)((Y +1.772*U)*Y_inv +0.5f);

				//Clip RGB Values
				if ((R>>8)!=0) iNHW[t]=( (R<0) ? 0 : 255 );
				else iNHW[t]=R;

				if ((G>>8)!=0) iNHW[t+1]=( (G<0) ? 0 : 255 );
				else iNHW[t+1]=G;

				if ((B>>8)!=0) iNHW[t+2]=( (B<0) ? 0 : 255 );
				else iNHW[t+2]=B;
			}
		}
	}
	else if (im->setup->quality_setting<LOW3)
	{
		if (im->setup->quality_setting==LOW4) Y_inv=1.012139; // 1/0.94
		else if (im->setup->quality_setting==LOW5) Y_inv=1.048174; // 1/0.906
		else if (im->setup->quality_setting==LOW6) Y_inv=1.138331; // 1/0.8
		else if (im->setup->quality_setting==LOW7) Y_inv=1.186945;
		else if (im->setup->quality_setting==LOW8) Y_inv=1.177434;
		else if (im->setup->quality_setting==LOW9) Y_inv=1.190611;
		else if (im->setup->quality_setting==LOW10) Y_inv=1.281502;
		else if (im->setup->quality_setting==LOW11) Y_inv=1.392014;
		else if (im->setup->quality_setting==LOW12) Y_inv=1.521263;
		else if (im->setup->quality_setting==LOW13) Y_inv=1.587597;
		else if (im->setup->quality_setting==LOW14) Y_inv=1.665887;
		else if (im->setup->quality_setting==LOW15) Y_inv=1.741126;
		else if (im->setup->quality_setting==LOW16) Y_inv=1.820444;
		else if (im->setup->quality_setting==LOW17) Y_inv=1.916257;
		else if (im->setup->quality_setting==LOW18) Y_inv=1.985939;
		else if (im->setup->quality_setting==LOW19) Y_inv=2.060881;

		for (i=0,t=0;i<SIZE_END;i+=(2*IM_DIM))
		{
			for (j=0,scan=i,t=(3*i);j<DIM_END;j++,scan++,t+=3)
			{
				Y = icolorY[scan]*298;
				U = icolorU[scan];
				V = icolorV[scan];

				//Matrix  YCbCr (or YUV) to RGB
				R = (((int)((Y         + 409*V + R_COMP)*Y_inv +128.5f))>>8);
				G = (((int)((Y - 100*U - 208*V + G_COMP)*Y_inv +128.5f))>>8);
				B = (((int)((Y + 516*U         + B_COMP)*Y_inv +128.5f))>>8);

				//Clip RGB Values
				if ((R>>8)!=0) iNHW[t]=( (R<0) ? 0 : 255 );
				else iNHW[t]=R;

				if ((G>>8)!=0) iNHW[t+1]=( (G<0) ? 0 : 255 );
				else iNHW[t+1]=G;

				if ((B>>8)!=0) iNHW[t+2]=( (B<0) ? 0 : 255 );
				else iNHW[t+2]=B;
			}
		}
	}

	free(im->im_bufferY);
	free(im->im_bufferU);
	free(im->im_bufferV);
}

void decode_image(image_buffer *im,decode_state *os,ntile *nt1,FILE *compressed_file)
{
	int nhw,stage,wavelet_order,end_transform,i,j,e=0,count,scan,exw1,res,nhw_selectII,width_chr420,height_chr420;
	short *im_nhw,*im_nhw2;
	unsigned char *nhw_scale,*nhw_chr;
	unsigned short *nhwresH1,*nhwresH2,*nhwresH1I;
	unsigned int *nhwresH3I;
	unsigned short *nhwres1,*nhwres2,*nhwres1I,*nhwres3I,*nhwres3,*nhwres4,*nhwres5,*nhwres6;

	wavelet_order=parse_file(im,os,nt1,compressed_file);
	
	retrieve_pixel_Y_comp(im,os,4*IM_SIZE,os->packet1,im->im_process);
	free(os->packet1);
	/* +2*IM_DIM zeroed: the neighbor checks on the last row read one row past the end */
	im->im_jpeg=(short*)calloc(4*IM_SIZE+2*IM_DIM,sizeof(short));
	im_nhw=(short*)im->im_jpeg;
	im_nhw2=(short*)im->im_process;

	// Y
	for (j=0,count=0;j<(IM_DIM<<1);)
	{
		for (i=0;i<IM_DIM;i++)
		{
			im_nhw[j]=im_nhw2[count];
			im_nhw[j+1]=im_nhw2[count+1];
			im_nhw[j+2]=im_nhw2[count+2];
			im_nhw[j+3]=im_nhw2[count+3];
	
			j+=(2*IM_DIM);
			im_nhw[j+3]=im_nhw2[count+4];
			im_nhw[j+2]=im_nhw2[count+5];
			im_nhw[j+1]=im_nhw2[count+6];
			im_nhw[j]=im_nhw2[count+7];

			j+=(2*IM_DIM);
			count+=8;
		}

		j-=((4*IM_SIZE)-4);
	}

	if (im->setup->quality_setting>LOW8)
	{
	nhwres1I=(unsigned short*)calloc((os->nhw_res1_bit_len<<3)+2,sizeof(short));stage=0;

	if (os->nhw_res1[0]==127)
	{
		count=1;
	}
	else 
	{
		nhwres1I[stage++]=(os->nhw_res1[0]<<1);count=0;
	}

	for (i=1;i<os->nhw_res1_len;i++)
	{
		if (stage>(int)(os->nhw_res1_bit_len<<3)) break;
		if (os->nhw_res1[i]>=128)
		{
			e=(os->nhw_res1[i]-128);e>>=4;
			scan=os->nhw_res1[i]&15;
			if (os->nhw_res1[i-1]!=127) j=(nhwres1I[stage-1]&255)+(e<<1);
			else {os->nhw_res1[i]=127;count+=2;continue;}

			if (j>=254) {count++;os->nhw_res1[i]=127;}
			else nhwres1I[stage++]=(j)+(count<<8);

			j+=(scan<<1);
			if (j>=254) {count++;os->nhw_res1[i]=127;}
			else nhwres1I[stage++]=(j)+(count<<8);
		}
		else
		{
			if (os->nhw_res1[i]==127) count++;
			else
			{
				if ((os->nhw_res1[i-1]!=127) && ((os->nhw_res1[i]<<1)<(nhwres1I[stage-1]&255))) count++;

				nhwres1I[stage++]=(os->nhw_res1[i]<<1)+(count<<8);
			}
		}
	}

	for (i=0,count=0;i<os->nhw_res1_bit_len;i++)
	{
		nhwres1I[count++]+=os->nhw_res1_bit[i]>>7;
		nhwres1I[count++]+=(os->nhw_res1_bit[i]>>6)&1;
		nhwres1I[count++]+=(os->nhw_res1_bit[i]>>5)&1;
		nhwres1I[count++]+=(os->nhw_res1_bit[i]>>4)&1;
		nhwres1I[count++]+=(os->nhw_res1_bit[i]>>3)&1;
		nhwres1I[count++]+=(os->nhw_res1_bit[i]>>2)&1;
		nhwres1I[count++]+=(os->nhw_res1_bit[i]>>1)&1;
		nhwres1I[count++]+=os->nhw_res1_bit[i]&1;
	}

	free(os->nhw_res1);
	free(os->nhw_res1_bit);

	os->end_ch_res=0;os->d_size_tree1=0;
	for (i=0,count=0;i<os->nhw_res1_bit_len-1;i++)
	{
		if (!(os->nhw_res1_word[i]>>7)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res1_word[i]>>6)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res1_word[i]>>5)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res1_word[i]>>4)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res1_word[i]>>3)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res1_word[i]>>2)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res1_word[i]>>1)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!(os->nhw_res1_word[i]&1)) os->d_size_tree1++;else os->end_ch_res++;
	}

	nhwres1=(unsigned short*)malloc(os->end_ch_res*sizeof(short));
	nhwres2=(unsigned short*)malloc(os->d_size_tree1*sizeof(short));

	for (i=0,count=0,scan=0,res=0;i<os->nhw_res1_bit_len-1;i++)
	{
		if (!(os->nhw_res1_word[i]>>7)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++]; 
		if (!((os->nhw_res1_word[i]>>6)&1)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++];
		if (!((os->nhw_res1_word[i]>>5)&1)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++];
		if (!((os->nhw_res1_word[i]>>4)&1)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++];
		if (!((os->nhw_res1_word[i]>>3)&1)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++];
		if (!((os->nhw_res1_word[i]>>2)&1)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++];
		if (!((os->nhw_res1_word[i]>>1)&1)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++];
		if (!(os->nhw_res1_word[i]&1)) nhwres2[scan++]=nhwres1I[count++];else nhwres1[res++]=nhwres1I[count++];
	}

	free(nhwres1I);
	free(os->nhw_res1_word);

	os->nhw_res1_bit_len=os->end_ch_res;
	os->nhw_res2_bit_len=os->d_size_tree1;
	
	}

////////////////////////////////////////////////////////////////////////////////////////////////

	if (im->setup->quality_setting>=HIGH1)
	{

	nhwresH1I=(unsigned short*)calloc((os->nhw_res5_bit_len<<3)+2,sizeof(short));stage=0;

	if (os->nhw_res5[0]==127)
	{
		count=1;
	}
	else 
	{
		nhwresH1I[stage++]=(os->nhw_res5[0]<<1);count=0;
	}

	for (i=1;i<os->nhw_res5_len;i++)
	{
		if (stage>(int)(os->nhw_res5_bit_len<<3)) break;
		if (os->nhw_res5[i]>=128)
		{
			e=(os->nhw_res5[i]-128);e>>=4;
			scan=os->nhw_res5[i]&15;
			if (os->nhw_res5[i-1]!=127) j=(nhwresH1I[stage-1]&255)+(e<<1);
			else {os->nhw_res5[i]=127;count+=2;continue;}

			if (j>=254) {count++;os->nhw_res5[i]=127;}
			else nhwresH1I[stage++]=(j)+(count<<8);

			j+=(scan<<1);
			if (j>=254) {count++;os->nhw_res5[i]=127;}
			else nhwresH1I[stage++]=(j)+(count<<8);
		}
		else
		{
			if (os->nhw_res5[i]==127) count++;
			else
			{
				if ((os->nhw_res5[i-1]!=127) && ((os->nhw_res5[i]<<1)<(nhwresH1I[stage-1]&255))) count++;

				nhwresH1I[stage++]=(os->nhw_res5[i]<<1)+(count<<8);
			}
		}
	}

	for (i=0,count=0;i<os->nhw_res5_bit_len;i++)
	{
		nhwresH1I[count++]+=os->nhw_res5_bit[i]>>7;
		nhwresH1I[count++]+=(os->nhw_res5_bit[i]>>6)&1;
		nhwresH1I[count++]+=(os->nhw_res5_bit[i]>>5)&1;
		nhwresH1I[count++]+=(os->nhw_res5_bit[i]>>4)&1;
		nhwresH1I[count++]+=(os->nhw_res5_bit[i]>>3)&1;
		nhwresH1I[count++]+=(os->nhw_res5_bit[i]>>2)&1;
		nhwresH1I[count++]+=(os->nhw_res5_bit[i]>>1)&1;
		nhwresH1I[count++]+=os->nhw_res5_bit[i]&1;
	}

	free(os->nhw_res5);
	free(os->nhw_res5_bit);

	os->end_ch_res=0;os->d_size_tree1=0;
	for (i=0,count=0;i<os->nhw_res5_bit_len-1;i++)
	{
		if (!(os->nhw_res5_word[i]>>7)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res5_word[i]>>6)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res5_word[i]>>5)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res5_word[i]>>4)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res5_word[i]>>3)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res5_word[i]>>2)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res5_word[i]>>1)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!(os->nhw_res5_word[i]&1)) os->d_size_tree1++;else os->end_ch_res++;
	}

	nhwresH1=(unsigned short*)malloc(os->end_ch_res*sizeof(short));
	nhwresH2=(unsigned short*)malloc(os->d_size_tree1*sizeof(short));

	for (i=0,count=0,scan=0,res=0;i<os->nhw_res5_bit_len-1;i++)
	{
		if (!(os->nhw_res5_word[i]>>7)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++]; 
		if (!((os->nhw_res5_word[i]>>6)&1)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++];
		if (!((os->nhw_res5_word[i]>>5)&1)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++];
		if (!((os->nhw_res5_word[i]>>4)&1)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++];
		if (!((os->nhw_res5_word[i]>>3)&1)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++];
		if (!((os->nhw_res5_word[i]>>2)&1)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++];
		if (!((os->nhw_res5_word[i]>>1)&1)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++];
		if (!(os->nhw_res5_word[i]&1)) nhwresH2[scan++]=nhwresH1I[count++];else nhwresH1[res++]=nhwresH1I[count++];
	}

	free(nhwresH1I);
	free(os->nhw_res5_word);

	os->nhw_res5_bit_len=os->end_ch_res;
	os->nhw_res5_len=os->d_size_tree1;

	}

////////////////////////////////////////////////////////////////////////////////////////////////////////////

	if (im->setup->quality_setting>HIGH1)
	{

	nhwresH3I=(unsigned int*)calloc((os->nhw_res6_bit_len<<3)+2,sizeof(int));stage=0;

	if (os->nhw_res6[0]==127)
	{
		count=IM_DIM;
	}
	else 
	{
		nhwresH3I[stage++]=(os->nhw_res6[0]<<1);count=0;
	}

	for (i=1;i<os->nhw_res6_len;i++)
	{
		if (stage>(int)(os->nhw_res6_bit_len<<3)) break;
		if (os->nhw_res6[i]>=128)
		{
			e=(os->nhw_res6[i]-128);e>>=4;
			scan=os->nhw_res6[i]&15;
			if (os->nhw_res6[i-1]!=127) j=(nhwresH3I[stage-1]&255)+(e<<1);
			else {os->nhw_res6[i]=127;count+=(2*IM_DIM);continue;}

			if (j>=254) {count+=IM_DIM;os->nhw_res6[i]=127;}
			else nhwresH3I[stage++]=(j)+count;

			j+=(scan<<1);
			if (j>=254) {count+=IM_DIM;os->nhw_res6[i]=127;}
			else nhwresH3I[stage++]=(j)+count;
		}
		else
		{
			if (os->nhw_res6[i]==127) count+=IM_DIM;
			else
			{
				if ((os->nhw_res6[i-1]!=127) && ((os->nhw_res6[i]<<1)<(nhwresH3I[stage-1]&255))) count+=IM_DIM;

				nhwresH3I[stage++]=(os->nhw_res6[i]<<1)+count;
			}
		}
	}

	for (i=0,count=0;i<os->nhw_res6_bit_len;i++)
	{
		nhwresH3I[count++]+=os->nhw_res6_bit[i]>>7;
		nhwresH3I[count++]+=(os->nhw_res6_bit[i]>>6)&1;
		nhwresH3I[count++]+=(os->nhw_res6_bit[i]>>5)&1;
		nhwresH3I[count++]+=(os->nhw_res6_bit[i]>>4)&1;
		nhwresH3I[count++]+=(os->nhw_res6_bit[i]>>3)&1;
		nhwresH3I[count++]+=(os->nhw_res6_bit[i]>>2)&1;
		nhwresH3I[count++]+=(os->nhw_res6_bit[i]>>1)&1;
		nhwresH3I[count++]+=os->nhw_res6_bit[i]&1;
	}

	free(os->nhw_res6);
	free(os->nhw_res6_bit);

	os->end_ch_res=0;os->d_size_tree1=0;
	for (i=0,count=0;i<os->nhw_res6_bit_len-1;i++)
	{
		if (!(os->nhw_res6_word[i]>>7)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res6_word[i]>>6)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res6_word[i]>>5)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res6_word[i]>>4)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res6_word[i]>>3)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res6_word[i]>>2)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!((os->nhw_res6_word[i]>>1)&1)) os->d_size_tree1++;else os->end_ch_res++;
		if (!(os->nhw_res6_word[i]&1)) os->d_size_tree1++;else os->end_ch_res++;
	}

	os->nhwresH3=(unsigned int*)malloc(os->end_ch_res*sizeof(int));
	os->nhwresH4=(unsigned int*)malloc(os->d_size_tree1*sizeof(int));

	for (i=0,count=0,scan=0,res=0;i<os->nhw_res6_bit_len-1;i++)
	{
		if (!(os->nhw_res6_word[i]>>7)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++]; 

		if (!((os->nhw_res6_word[i]>>6)&1)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++];

		if (!((os->nhw_res6_word[i]>>5)&1)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++];

		if (!((os->nhw_res6_word[i]>>4)&1)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++];

		if (!((os->nhw_res6_word[i]>>3)&1)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++];

		if (!((os->nhw_res6_word[i]>>2)&1)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++];

		if (!((os->nhw_res6_word[i]>>1)&1)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++];

		if (!(os->nhw_res6_word[i]&1)) os->nhwresH4[scan++]=nhwresH3I[count++];
		else os->nhwresH3[res++]=nhwresH3I[count++];
	}

	free(nhwresH3I);
	free(os->nhw_res6_word);

	os->nhw_res6_bit_len=os->end_ch_res;
	os->nhw_res6_len=os->d_size_tree1;

	}

///////////////////////////////////////////////////////////////////////////////////////////////////////////

	if (im->setup->quality_setting>=LOW1)
	{

	nhwres3I=(unsigned short*)calloc((os->nhw_res3_bit_len<<3)+2,sizeof(short));stage=0;
	os->d_size_tree1=0;os->end_ch_res=0;os->res_f1=0;os->res_f2=0;

	if (os->nhw_res3[0]==127)
	{
		count=1;
	}
	else 
	{
		nhwres3I[stage++]=(os->nhw_res3[0]<<1);count=0;
	}

	for (i=1;i<os->nhw_res3_len;i++)
	{
		if (stage>(int)(os->nhw_res3_bit_len<<3)) break;
		if (os->nhw_res3[i]>=128)
		{
			e=(os->nhw_res3[i]-128);e>>=4;
			scan=os->nhw_res3[i]&15;
			if (os->nhw_res3[i-1]!=127) j=(nhwres3I[stage-1]&255)+(e<<1);
			else {os->nhw_res3[i]=127;count+=2;continue;}

			if (j>=254) {count++;os->nhw_res3[i]=127;}
			else nhwres3I[stage++]=(j)+(count<<8);

			j+=(scan<<1);
			if (j>=254) {count++;os->nhw_res3[i]=127;}
			else nhwres3I[stage++]=(j)+(count<<8);
		}
		else
		{
			if (os->nhw_res3[i]==127) count++;
			else
			{
				if ((os->nhw_res3[i-1]!=127) && ((os->nhw_res3[i]<<1)<(nhwres3I[stage-1]&255))) count++;

				nhwres3I[stage++]=(os->nhw_res3[i]<<1)+(count<<8);
			}
		}
	}

	for (i=0,count=0;i<os->nhw_res3_bit_len;i++)
	{
		nhwres3I[count++]+=os->nhw_res3_bit[i]>>7;
		nhwres3I[count++]+=(os->nhw_res3_bit[i]>>6)&1;
		nhwres3I[count++]+=(os->nhw_res3_bit[i]>>5)&1;
		nhwres3I[count++]+=(os->nhw_res3_bit[i]>>4)&1;
		nhwres3I[count++]+=(os->nhw_res3_bit[i]>>3)&1;
		nhwres3I[count++]+=(os->nhw_res3_bit[i]>>2)&1;
		nhwres3I[count++]+=(os->nhw_res3_bit[i]>>1)&1;
		nhwres3I[count++]+=os->nhw_res3_bit[i]&1;
	}

	free(os->nhw_res3);
	free(os->nhw_res3_bit);

	nhwres3=(unsigned short*)malloc((os->nhw_res3_bit_len<<3)*sizeof(short));
	nhwres4=(unsigned short*)malloc((os->nhw_res3_bit_len<<3)*sizeof(short));
	nhwres5=(unsigned short*)malloc((os->nhw_res3_bit_len<<3)*sizeof(short));
	nhwres6=(unsigned short*)malloc((os->nhw_res3_bit_len<<3)*sizeof(short));

	for (i=0,count=0,scan=0,res=0;i<((os->nhw_res3_bit_len<<1)-2);i++)
	{
		nhw_selectII=((os->nhw_res3_word[i]>>6)&3);

		if (!nhw_selectII) {nhwres4[os->d_size_tree1++]=nhwres3I[count++];}
		else if (nhw_selectII==1) {nhwres3[os->end_ch_res++]=nhwres3I[count++];}
		else if (nhw_selectII==2) {nhwres5[os->res_f1++]=nhwres3I[count++];}
		else {nhwres6[os->res_f2++]=nhwres3I[count++];}

		nhw_selectII=((os->nhw_res3_word[i]>>4)&3);

		if (!nhw_selectII) {nhwres4[os->d_size_tree1++]=nhwres3I[count++];}
		else if (nhw_selectII==1) {nhwres3[os->end_ch_res++]=nhwres3I[count++];}
		else if (nhw_selectII==2) {nhwres5[os->res_f1++]=nhwres3I[count++];}
		else {nhwres6[os->res_f2++]=nhwres3I[count++];}

		nhw_selectII=((os->nhw_res3_word[i]>>2)&3);

		if (!nhw_selectII) {nhwres4[os->d_size_tree1++]=nhwres3I[count++];}
		else if (nhw_selectII==1) {nhwres3[os->end_ch_res++]=nhwres3I[count++];}
		else if (nhw_selectII==2) {nhwres5[os->res_f1++]=nhwres3I[count++];}
		else {nhwres6[os->res_f2++]=nhwres3I[count++];}

		nhw_selectII=(os->nhw_res3_word[i]&3);

		if (!nhw_selectII) {nhwres4[os->d_size_tree1++]=nhwres3I[count++];}
		else if (nhw_selectII==1) {nhwres3[os->end_ch_res++]=nhwres3I[count++];}
		else if (nhw_selectII==2) {nhwres5[os->res_f1++]=nhwres3I[count++];}
		else {nhwres6[os->res_f2++]=nhwres3I[count++];}


	}

	free(nhwres3I);
	free(os->nhw_res3_word);

	}
	
	if (im->setup->quality_setting>LOW8)
	{

	for (i=0;i<(2*IM_SIZE);i+=(2*IM_DIM))
	{
		for (scan=i,j=0;j<(2*IM_DIM);j++,scan++)
		{
			if (im_nhw[scan]>1000)
			{
				if (im_nhw[scan]==1008)
				{
					im->im_jpeg[scan-1]=5;im->im_jpeg[scan+1]=5;
					if (j<IM_DIM) im->im_jpeg[scan]=5;else im->im_jpeg[scan]=6;
				}
				else if (im_nhw[scan]==1009)
				{
					im->im_jpeg[scan-1]=-5;im->im_jpeg[scan+1]=-5;
					if (j<IM_DIM) im->im_jpeg[scan]=-6;else im->im_jpeg[scan]=-7;
				}
				else if (im_nhw[scan]==1010)
				{
					im->im_jpeg[scan]=5;im->im_jpeg[scan+1]=5;
					im->im_jpeg[scan+(2*IM_DIM)]=5;im->im_jpeg[scan+(2*IM_DIM+1)]=5;
				}
				else if (im_nhw[scan]==1011)
				{
					im->im_jpeg[scan]=-5;im->im_jpeg[scan+1]=-5;
					im->im_jpeg[scan+(2*IM_DIM)]=-5;im->im_jpeg[scan+(2*IM_DIM+1)]=-5;
				}
				else if (im_nhw[scan]==1006)
				{
					im->im_jpeg[scan]=-6;im->im_jpeg[scan+1]=-6;
				}
				else if (im_nhw[scan]==1007)
				{
					im->im_jpeg[scan]=6;im->im_jpeg[scan+1]=6;
				}
			}
		}
	}

	for (i=(2*IM_SIZE);i<(4*IM_SIZE);i+=(2*IM_DIM))
	{
		for (scan=i,j=0;j<(IM_DIM);j++,scan++)
		{
			if (im_nhw[scan]>1000)
			{
				if (im_nhw[scan]==1008)
				{
					im->im_jpeg[scan-1]=5;im->im_jpeg[scan]=6;im->im_jpeg[scan+1]=5;
				}
				else if (im_nhw[scan]==1009)
				{
					im->im_jpeg[scan-1]=-5;im->im_jpeg[scan]=-7;im->im_jpeg[scan+1]=-5;
				}
				else if (im_nhw[scan]==1006)
				{
					if (scan<(2*IM_SIZE)) {im->im_jpeg[scan]=-7;im->im_jpeg[scan+1]=-7;}
					else if ((scan&511)<IM_DIM) {im->im_jpeg[scan]=-7;im->im_jpeg[scan+1]=-7;}
					else {im->im_jpeg[scan-IM_DIM]=-7;im->im_jpeg[scan-(3*IM_DIM)]=-7;im->im_jpeg[scan]=0;}
				}
				else if (im_nhw[scan]==1007)
				{
					if (scan<(2*IM_SIZE)) {im->im_jpeg[scan]=7;im->im_jpeg[scan+1]=7;}
					else if ((scan&511)<IM_DIM) {im->im_jpeg[scan]=7;im->im_jpeg[scan+1]=7;}
					else {im->im_jpeg[scan-IM_DIM]=7;im->im_jpeg[scan-(3*IM_DIM)]=7;im->im_jpeg[scan]=0;}
				}
			}
		}
	}

	for (i=(2*IM_SIZE);i<(4*IM_SIZE);i+=(2*IM_DIM))
	{
		for (scan=i+IM_DIM,j=IM_DIM;j<(2*IM_DIM);j++,scan++)
		{
			if (im_nhw[scan]>1000)
			{
				if (im_nhw[scan]==1008)
				{
					im->im_jpeg[scan-1]=5;im->im_jpeg[scan]=6;im->im_jpeg[scan+1]=5;
				}
				else if (im_nhw[scan]==1009)
				{
					im->im_jpeg[scan-1]=-5;im->im_jpeg[scan]=-7;im->im_jpeg[scan+1]=-5;
				}
				else if (im_nhw[scan]==1006)
				{
					if (scan<(2*IM_SIZE)) {im->im_jpeg[scan]=-7;im->im_jpeg[scan+1]=-7;}
					else if ((scan&511)<IM_DIM) {im->im_jpeg[scan]=-7;im->im_jpeg[scan+1]=-7;}
					else {im->im_jpeg[scan-IM_DIM]=-7;im->im_jpeg[scan-(3*IM_DIM)]=-7;im->im_jpeg[scan]=0;}
				}
				else if (im_nhw[scan]==1007)
				{
					if (scan<(2*IM_SIZE)) {im->im_jpeg[scan]=7;im->im_jpeg[scan+1]=7;}
					else if ((scan&511)<IM_DIM) {im->im_jpeg[scan]=7;im->im_jpeg[scan+1]=7;}
					else {im->im_jpeg[scan-IM_DIM]=7;im->im_jpeg[scan-(3*IM_DIM)]=7;im->im_jpeg[scan]=0;}
				}
			}
			else if (abs(im_nhw[scan])>8 && abs(im_nhw[scan])<16 && im->setup->quality_setting<HIGH3)
			{
				if (j>IM_DIM && j<((2*IM_DIM)-1))
				{
					if (abs(im_nhw[scan-1])<8) count++;
					if (abs(im_nhw[scan+1])<8) count++;
					if (abs(im_nhw[scan-(2*IM_DIM)])<8) count++;
					if (abs(im_nhw[scan+(2*IM_DIM)])<8) count++;

					if (count>=2)
					{
						if (im_nhw[scan]>0) im_nhw[scan]++;
						else im_nhw[scan]--;
					}

					count=0;
				}
			}
		}
	}
	
	}
	else
	{
	
	for (i=(2*IM_SIZE);i<(4*IM_SIZE);i+=(2*IM_DIM))
	{
		for (scan=i+IM_DIM,j=IM_DIM;j<(2*IM_DIM);j++,scan++)
		{
			if (abs(im_nhw[scan])>8 && abs(im_nhw[scan])<16 && im->setup->quality_setting<HIGH3)
			{
				if (j>IM_DIM && j<((2*IM_DIM)-1))
				{
					if (abs(im_nhw[scan-1])<8) count++;
					if (abs(im_nhw[scan+1])<8) count++;
					if (abs(im_nhw[scan-(2*IM_DIM)])<8) count++;
					if (abs(im_nhw[scan+(2*IM_DIM)])<8) count++;

					if (count>=2)
					{
						if (im_nhw[scan]>0) im_nhw[scan]++;
						else im_nhw[scan]--;
					}

					count=0;
				}
			}
		}
	}
	
	}

	nhw=0;
	for (i=0;i<(4*IM_SIZE>>2);i+=(2*IM_DIM))
	{
		for (scan=i,j=0;j<(IM_DIM>>1);j++) 
		{
			im->im_jpeg[scan++]=os->res_comp[nhw++];
		}
	}

	if (im->setup->quality_setting>LOW3)
	{
	for (i=0,e=0,count=0;i<os->nhw_res4_len;i++)
	{
		if (os->nhw_res4[i]==128) count++;
		else if (os->nhw_res4[i]>128) 
		{
			e=(count<<9)+os->nhw_res4[i]-129;
			if (!(im->im_jpeg[e]&1)) im->im_jpeg[e]++;
			if (!(im->im_jpeg[e+1]&1)) im->im_jpeg[e+1]++;
			if (!(im->im_jpeg[e+2]&1)) im->im_jpeg[e+2]++;
			if (!(im->im_jpeg[e+3]&1)) im->im_jpeg[e+3]++;
			//printf("\n %d",e);
			count++;
		}
		else 
		{
			e=(count<<9)+os->nhw_res4[i]-1;
			if (!(im->im_jpeg[e]&1)) im->im_jpeg[e]++;
			if (!(im->im_jpeg[e+1]&1)) im->im_jpeg[e+1]++;
			if (!(im->im_jpeg[e+2]&1)) im->im_jpeg[e+2]++;
			if (!(im->im_jpeg[e+3]&1)) im->im_jpeg[e+3]++;
			//printf("\n %d",e);
		}
	}

	free(os->nhw_res4);
	}

	for (i=0,exw1=0;i<os->exw_Y_end;i+=3,exw1+=3)
	{
		if (!os->exw_Y[i] && !os->exw_Y[i+1]) break;

		if (os->exw_Y[i+1]>=128) {scan=os->exw_Y[i+2]+255;os->exw_Y[i+1]-=128;}
		else {scan=-os->exw_Y[i+2];}

		count=(os->exw_Y[i]<<9)+os->exw_Y[i+1];

		im->im_jpeg[count]=scan;

	}
	
	if (im->setup->quality_setting<=LOW4)
	{
		for (i=(2*IM_DIM);i<((2*IM_SIZE)-(2*IM_DIM));i+=(2*IM_DIM))
		{
			for (scan=i+1,j=1;j<IM_DIM-1;j++,scan++) 
			{
				if (abs(im_nhw[scan])>8)
				{
					if (abs(im_nhw[scan-(2*IM_DIM+1)])>16) continue;
					if (abs(im_nhw[scan-(2*IM_DIM)])>8) continue;
					if (abs(im_nhw[scan-(2*IM_DIM-1)])>16) continue;
					if (abs(im_nhw[scan-1])>8) continue;
					if (abs(im_nhw[scan+1])>8) continue;
					if (abs(im_nhw[scan+(2*IM_DIM-1)])>16) continue;
					if (abs(im_nhw[scan+(2*IM_DIM)])>8) continue;
					if (abs(im_nhw[scan+(2*IM_DIM+1)])>16) continue;
			
					if (i>=IM_SIZE || j>=(IM_DIM>>1))
					{
						if (im_nhw[scan]>0) im_nhw[scan]--;
						else im_nhw[scan]++;
					}
				}
			}
		}
	}
	else
	{
		for (i=(2*IM_DIM);i<((2*IM_SIZE)-(2*IM_DIM));i+=(2*IM_DIM))
		{
			for (scan=i+1,j=1;j<IM_DIM-1;j++,scan++) 
			{
				if (abs(im_nhw[scan])>8)
				{
					if (abs(im_nhw[scan-(2*IM_DIM+1)])>8) continue;
					if (abs(im_nhw[scan-(2*IM_DIM)])>8) continue;
					if (abs(im_nhw[scan-(2*IM_DIM-1)])>8) continue;
					if (abs(im_nhw[scan-1])>8) continue;
					if (abs(im_nhw[scan+1])>8) continue;
					if (abs(im_nhw[scan+(2*IM_DIM-1)])>8) continue;
					if (abs(im_nhw[scan+(2*IM_DIM)])>8) continue;
					if (abs(im_nhw[scan+(2*IM_DIM+1)])>8) continue;
			
					if (i>=IM_SIZE || j>=(IM_DIM>>1))
					{
						if (im_nhw[scan]>0) im_nhw[scan]--;
						else im_nhw[scan]++;
					}
				}
			}
		}
	}

	end_transform=0;
	im->setup->wavelet_type=WVLTS_53;
	wavelet_order=im->setup->wvlts_order;
	//for (stage=wavelet_order-1;stage>=0;stage--) wavelet_synthesis(im,(2*IM_DIM)>>stage,end_transform++,1);
	im_nhw2=(short*)im->im_process;

	wavelet_synthesis(im,(2*IM_DIM)>>1,end_transform++,1);

	if (im->setup->quality_setting>=HIGH1)
	{
		for (i=0;i<os->nhw_res5_bit_len;i++) 
		{
			im_nhw2[((nhwresH1[i]&65280)<<1)+(nhwresH1[i]&255)]-=3;
		}
		free(nhwresH1);

		for (i=0;i<os->nhw_res5_len;i++) 
		{
			im_nhw2[((nhwresH2[i]&65280)<<1)+(nhwresH2[i]&255)]+=3;
		}
		free(nhwresH2);
	}
	
	if (im->setup->quality_setting>LOW8)
	{
		if (im->setup->quality_setting>=LOW2) e=5;
		else if (im->setup->quality_setting>=LOW5) e=7;
		else e=9;

		for (i=0;i<os->nhw_res1_bit_len;i++) 
		{
			im_nhw2[((nhwres1[i]&65280)<<1)+(nhwres1[i]&255)]-=e;
		}
		free(nhwres1);

		for (i=0;i<os->nhw_res2_bit_len;i++) 
		{
			im_nhw2[((nhwres2[i]&65280)<<1)+(nhwres2[i]&255)]+=e;
		}
		free(nhwres2);
	}


	if (im->setup->quality_setting>=LOW1)
	{
		for (i=0;i<os->end_ch_res;i++) 
		{
			im_nhw2[((nhwres3[i]&65280)<<1)+(nhwres3[i]&255)]-=4;
			im_nhw2[((nhwres3[i]&65280)<<1)+(nhwres3[i]&255)+(2*IM_DIM)]-=3;
		}
		free(nhwres3);

		for (i=0;i<os->d_size_tree1;i++) 
		{
			im_nhw2[((nhwres4[i]&65280)<<1)+(nhwres4[i]&255)]+=4;
			im_nhw2[((nhwres4[i]&65280)<<1)+(nhwres4[i]&255)+(2*IM_DIM)]+=3;
		}
		free(nhwres4);

		for (i=0;i<os->res_f1;i++) 
		{
			im_nhw2[((nhwres5[i]&65280)<<1)+(nhwres5[i]&255)]+=2;
			im_nhw2[((nhwres5[i]&65280)<<1)+(nhwres5[i]&255)+(2*IM_DIM)]+=2;
			im_nhw2[((nhwres5[i]&65280)<<1)+(nhwres5[i]&255)+(4*IM_DIM)]+=2;
		}
		free(nhwres5);

		for (i=0;i<os->res_f2;i++) 
		{
			im_nhw2[((nhwres6[i]&65280)<<1)+(nhwres6[i]&255)]-=2;
			im_nhw2[((nhwres6[i]&65280)<<1)+(nhwres6[i]&255)+(2*IM_DIM)]-=2;
			im_nhw2[((nhwres6[i]&65280)<<1)+(nhwres6[i]&255)+(4*IM_DIM)]-=2;
		}
		free(nhwres6);
	}

	for (i=(2*IM_DIM),stage=0;i<((2*IM_SIZE)-(2*IM_DIM));i+=(2*IM_DIM))
	{
		for (scan=i+1,j=1;j<(IM_DIM-2);j++,scan++)
		{
			res	   =   (im_nhw2[scan]<<3) -
						im_nhw2[scan-1]-im_nhw2[scan+1]-
						im_nhw2[scan-(2*IM_DIM)]-im_nhw2[scan+(2*IM_DIM)]-
						im_nhw2[scan-(2*IM_DIM+1)]-im_nhw2[scan+(2*IM_DIM-1)]-
						im_nhw2[scan-(2*IM_DIM-1)]-im_nhw2[scan+(2*IM_DIM+1)];

			j++;scan++;

			count   =  (im_nhw2[scan]<<3) -
						im_nhw2[scan-1]-im_nhw2[scan+1]-
						im_nhw2[scan-(2*IM_DIM)]-im_nhw2[scan+(2*IM_DIM)]-
						im_nhw2[scan-(2*IM_DIM+1)]-im_nhw2[scan+(2*IM_DIM-1)]-
						im_nhw2[scan-(2*IM_DIM-1)]-im_nhw2[scan+(2*IM_DIM+1)];


			if (res>41 && res<108 && count<16)
			{
				im_nhw2[scan-1]+=16000;stage++;
			}
			else if (res<-41 && res>-108 && count>-16)
			{
				im_nhw2[scan-1]+=16000;stage++;
			}
			else if (count>41 && count<108 && res<16)
			{
				im_nhw2[scan]+=16000;stage++;
			}
			else if (count<-41 && count>-108 && res>-16)
			{
				im_nhw2[scan]+=16000;stage++;
			}
		}
	}

	nhwres1=(unsigned short*)malloc(stage*sizeof(short));

	for (i=(2*IM_DIM),count=0;i<((2*IM_SIZE)-(2*IM_DIM));i+=(2*IM_DIM))
	{
		for (scan=i,j=0;j<IM_DIM;j++,scan++)
		{
			if (im_nhw2[scan]>10000)
			{
				nhwres1[count++]=(i>>1)+j;	
				im_nhw2[scan]-=16000;
			}
		}
	}

	for (i=0;i<IM_DIM;i++,im_nhw+=(2*IM_DIM))
	{
		for (scan=i,j=0;j<IM_DIM;j++,scan+=(2*IM_DIM)) im_nhw[j]=im_nhw2[scan];
	}

	wavelet_synthesis2(im,os,(2*IM_DIM),end_transform,1);

	im_nhw=(short*)im->im_jpeg;

	for (i=0;i<count;i++)
	{
		scan=nhwres1[i]>>8;
		scan<<=10;
		scan+=(nhwres1[i]&255);

		res	   =   (im_nhw[scan]<<3) -
					im_nhw[scan-1]-im_nhw[scan+1]-
					im_nhw[scan-(2*IM_DIM)]-im_nhw[scan+(2*IM_DIM)]-
					im_nhw[scan-(2*IM_DIM+1)]-im_nhw[scan+(2*IM_DIM-1)]-
					im_nhw[scan-(2*IM_DIM-1)]-im_nhw[scan+(2*IM_DIM+1)];

		if (abs(res)<116)
		{
			im_nhw[scan]=((im_nhw[scan]<<2)
							+im_nhw[scan-1]+im_nhw[scan+1]+im_nhw[scan-(2*IM_DIM)]+im_nhw[scan+(2*IM_DIM)]+4)>>3;
		}
	}

	free(nhwres1);

	wavelet_synthesis(im,(2*IM_DIM),end_transform,3);
	
	free(im->im_jpeg);

	im_nhw=(short*)im->im_process;

	im->im_bufferY=(unsigned char*)malloc(4*IM_SIZE*sizeof(char));
	nhw_scale=(unsigned char*)im->im_bufferY;

	for (i=0;i<(4*IM_SIZE);i++)
	{
		if ((im_nhw[i]>>8)!=0)
		{
			if (im_nhw[i]<0) nhw_scale[i]=0;
			else if (im_nhw[i]>255) nhw_scale[i]=255;
		}
		else 
		{
			nhw_scale[i]=im_nhw[i];
		}
	}

	free(im->im_process);

	// U
	im->im_nhw3=(short*)calloc(2*IM_SIZE,sizeof(short));
	retrieve_pixel_UV_comp(im,os,(2*IM_SIZE-1),os->packet2,im->im_nhw3);
	free(os->packet2);

	im->im_jpeg=(short*)malloc(IM_SIZE*sizeof(short));
	im_nhw=(short*)im->im_jpeg;
	im_nhw2=(short*)im->im_nhw3;

	for (j=0,count=0;j<(IM_DIM);)
	{
		for (i=0;i<(IM_DIM>>1);i++)
		{
			im_nhw[j]=im_nhw2[count];
			im_nhw[j+1]=im_nhw2[count+2];
			im_nhw[j+2]=im_nhw2[count+4];
			im_nhw[j+3]=im_nhw2[count+6];
			im_nhw[j+4]=im_nhw2[count+8];
			im_nhw[j+5]=im_nhw2[count+10];
			im_nhw[j+6]=im_nhw2[count+12];
			im_nhw[j+7]=im_nhw2[count+14];
	
			j+=(IM_DIM);
			im_nhw[j+7]=im_nhw2[count+16];
			im_nhw[j+6]=im_nhw2[count+18];
			im_nhw[j+5]=im_nhw2[count+20];
			im_nhw[j+4]=im_nhw2[count+22];
			im_nhw[j+3]=im_nhw2[count+24];
			im_nhw[j+2]=im_nhw2[count+26];
			im_nhw[j+1]=im_nhw2[count+28];
			im_nhw[j]=im_nhw2[count+30];

			j+=(IM_DIM);
			count+=32;
		}

		j-=((IM_SIZE)-8);
	}

	/*for (i=0;i<(IM_SIZE>>1);i+=(IM_DIM))
	{
		for (scan=i,j=0;j<(IM_DIM>>1);j++,scan++) 
		{
			if (im->im_jpeg[scan]>0) im->im_jpeg[scan]--;
			else if (im->im_jpeg[scan]<0) im->im_jpeg[scan]++;
		}
	}*/

	if (im->setup->quality_setting>LOW5)
	{
		for (i=0,nhw=(IM_SIZE>>2);i<(IM_SIZE>>2);i+=IM_DIM)
		{
			for (j=0;j<(IM_DIM>>2);j++) 
			{
				im->im_jpeg[j+i]=os->res_comp[nhw++];
			}
		}
	}
	else
	{	
		for (i=0,nhw=(IM_SIZE>>2);i<(IM_SIZE>>2);i+=IM_DIM)
		{
			for (j=0;j<(IM_DIM>>2);j++) 
			{
				im->im_jpeg[j+i]=os->res_comp[nhw++]+1;
			}
		}

	}

	exw1+=2;
	i=exw1;

	for (;i<os->exw_Y_end;i+=3,exw1+=3)
	{
		if (!os->exw_Y[i] && !os->exw_Y[i+1]) break;

		if (os->exw_Y[i+1]>=128) {scan=os->exw_Y[i+2]+255;os->exw_Y[i+1]-=128;}
		else {scan=-os->exw_Y[i+2];}

		count=(os->exw_Y[i]<<8)+os->exw_Y[i+1];

		im->im_jpeg[count]=scan;

	}

	im->im_process=(short*)malloc(IM_SIZE*sizeof(short));

	end_transform=0;
	//for (stage=wavelet_order-1;stage>=0;stage--) wavelet_synthesis(im,IM_DIM>>stage,end_transform++,0);

	wavelet_synthesis(im,(IM_DIM>>1),end_transform++,0);

	im_nhw2=(short*)im->im_process;
	im_nhw=(short*)im->im_jpeg;

	for (i=0;i<(IM_SIZE>>1);i+=IM_DIM)
	{
		for (scan=i+(IM_DIM>>1),j=(IM_DIM>>1);j<IM_DIM;j++,scan++)
		{
			if (im_nhw[scan]>5000)
			{
				if (im_nhw[scan]==5005)
				{
					im_nhw2[scan-(IM_DIM>>1)]-=4;im_nhw2[scan-(IM_DIM>>1)+1]-=4;im_nhw[scan]=0;
				}
				else if (im_nhw[scan]==5006)
				{
					im_nhw2[scan-(IM_DIM>>1)]+=4;im_nhw2[scan-(IM_DIM>>1)+1]+=4;im_nhw[scan]=0;
				}
				else if (im_nhw[scan]==5003) 
				{
					im_nhw2[scan-(IM_DIM>>1)]-=6;im_nhw[scan]=0;
				}
				else if (im_nhw[scan]==5004)
				{
					im_nhw2[scan-(IM_DIM>>1)]+=6;im_nhw[scan]=0;
				}
			}
		}
	}

	for (i=(IM_SIZE>>1);i<(IM_SIZE);i+=IM_DIM)
	{
		for (scan=i,j=0;j<(IM_DIM);j++,scan++)
		{
			if (im_nhw[scan]>5000)
			{
				if (im_nhw[scan]==5005)
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]-=4;im_nhw2[scan-(IM_SIZE>>1)+1]-=4;im_nhw[scan]=0;
					}
					else
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]-=4;im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)+1]-=4;im_nhw[scan]=0;
					}
				}
				else if (im_nhw[scan]==5006)
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]+=4;im_nhw2[scan-(IM_SIZE>>1)+1]+=4;im_nhw[scan]=0;
					}
					else
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]+=4;im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)+1]+=4;im_nhw[scan]=0;
					}
				}
				else if (im_nhw[scan]==5003) 
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]-=6;im_nhw[scan]=0;
					}
					else
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]-=6;im_nhw[scan]=0;
					}
				}
				else if (im_nhw[scan]==5004)
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]+=6;im_nhw[scan]=0;
					}
					else 
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]+=6;im_nhw[scan]=0;
					}
				}
			}
		}
	}

	for (i=0;i<(IM_DIM>>1);i++,im_nhw+=(IM_DIM))
	{
		for (scan=i,j=0;j<(IM_DIM>>1);j++,scan+=(IM_DIM)) im_nhw[j]=im_nhw2[scan];
	}

	wavelet_synthesis(im,IM_DIM,end_transform,0);

	free(im->im_jpeg);

	im_nhw=(short*)im->im_process;
	
	if (im->setup->quality_setting<=LOW6) count=35;
	else count=60;

	for (i=IM_DIM;i<IM_SIZE-IM_DIM;i+=(IM_DIM))
	{
		for (scan=i+1,j=1;j<(IM_DIM-1);j++,scan++)
		{
			res	   =   (im_nhw[scan]<<3) -
						im_nhw[scan-1]-im_nhw[scan+1]-
						im_nhw[scan-(IM_DIM)]-im_nhw[scan+(IM_DIM)]-
						im_nhw[scan-(IM_DIM+1)]-im_nhw[scan+(IM_DIM-1)]-
						im_nhw[scan-(IM_DIM-1)]-im_nhw[scan+(IM_DIM+1)];

			if (abs(res)>count)
			{
				if (res>0)
				{
					if (res>160) im_nhw[scan]+=3;
					else if (res>count) im_nhw[scan]+=2;
				}
				else 
				{
					if (res<-160) im_nhw[scan]-=3;
					else if (res<-count) im_nhw[scan]-=2;
				}
			}
		}
	}

	for (i=0;i<IM_SIZE;i++) 
	{
		if ((im_nhw[i]>>8)!=0) 
		{
			if (im_nhw[i]<0) im_nhw[i]=0;
			else if (im_nhw[i]>255) im_nhw[i]=255;
		}
	}

	im->scale=(unsigned char*)malloc(2*IM_SIZE*sizeof(char));
	nhw_scale=(unsigned char*)im->scale;

	/*for (j=0;j<IM_DIM;j++)
	{
		for (i=0;i<(IM_SIZE-IM_DIM);i+=(IM_DIM))
		{
			im->scale[j+(2*i)]=im->im_process[j+i];
			im->scale[j+(2*i)+IM_DIM]=((im->im_process[j+i]+im->im_process[j+i+IM_DIM]+1)>>1);
		}

		im->scale[j+(2*IM_SIZE-2*IM_DIM)]=im->im_process[j+(IM_SIZE-IM_DIM)];
		im->scale[j+(2*IM_SIZE-IM_DIM)]=im->im_process[j+(IM_SIZE-IM_DIM)];

	}*/

	// faster version, row by row (same results as column by column, cache-friendly)
	
	if (nt1->tile_number==1 || nt1->tile_number==3)
	{
		width_chr420 = ((nt1->width&511)>>1)+1;
		
		if (width_chr420>IM_DIM) width_chr420 = IM_DIM;
		
		height_chr420 = (IM_SIZE-IM_DIM);
	}
	else if (nt1->tile_number==2)
	{
		height_chr420 = (((nt1->height&511)>>1)+1)*IM_DIM;
		
		if (height_chr420>(IM_SIZE-IM_DIM)) height_chr420 = (IM_SIZE-IM_DIM);
		
		width_chr420 = IM_DIM;
	}
	else
	{
		width_chr420 = IM_DIM;
		
		height_chr420 = (IM_SIZE-IM_DIM);
	}
	
	for (count=0,stage=0,i=0;i<height_chr420;i+=IM_DIM)
	{
		for (j=0,count=i,stage=(2*i);j<width_chr420;j++,stage++,count++)
		{
			nhw_scale[stage]=(im_nhw[count]);
			nhw_scale[stage+IM_DIM]=((im_nhw[count]+im_nhw[count+IM_DIM]+1)>>1);
		}
	}
	
	if (height_chr420>=(IM_SIZE-IM_DIM))
	{
		for (j=0;j<width_chr420;j++)
		{
			nhw_scale[j+(2*IM_SIZE-2*IM_DIM)]=im_nhw[j+(IM_SIZE-IM_DIM)];
			nhw_scale[j+(2*IM_SIZE-IM_DIM)]=im_nhw[j+(IM_SIZE-IM_DIM)];
		}
	}

	free(im->im_process);
	im->im_bufferU=(unsigned char*)malloc(4*IM_SIZE*sizeof(char));
	nhw_chr=(unsigned char*)im->im_bufferU;

	/*for (i=0,e=0;i<(4*IM_SIZE);i+=(IM_DIM*2),e+=IM_DIM)
	{
		for (j=0;j<IM_DIM-1;j++)
		{
			im->im_bufferU[(j*2)+i]=im->scale[j+e];
			im->im_bufferU[(j*2)+1+i]=(im->scale[j+e]+im->scale[j+e+1]+1)>>1;
		}

		im->im_bufferU[(IM_DIM*2)-2+i]=im->scale[IM_DIM-1+e];
		im->im_bufferU[(IM_DIM*2)-1+i]=im->scale[IM_DIM-1+e];
	}*/
	
	if (nt1->tile_number==1 || nt1->tile_number==3)
	{
		width_chr420 = ((nt1->width&511)>>1)+1;
		
		if (width_chr420>(IM_DIM-1)) width_chr420 = IM_DIM-1;
		
		height_chr420 = (4*IM_SIZE);
	}
	else if (nt1->tile_number==2)
	{
		height_chr420 = (nt1->height&511)*2*IM_DIM;
		
		if (height_chr420>(4*IM_SIZE)) height_chr420 = (4*IM_SIZE);
		
		width_chr420 = IM_DIM-1;
	}
	else
	{
		width_chr420 = IM_DIM-1;
		
		height_chr420 = (4*IM_SIZE);
	}

	//faster version
	for (i=0,res=0;i<height_chr420;i+=(IM_DIM*2),res+=IM_DIM)
	{
		for (j=0,stage=res,count=i;j<width_chr420;j++,stage++) 
		{
			nhw_chr[count++]=nhw_scale[stage];
			nhw_chr[count++]=(nhw_scale[stage]+nhw_scale[stage+1]+1)>>1;
		}

		im->im_bufferU[count++]=nhw_scale[stage];
		im->im_bufferU[count]=nhw_scale[stage];
	}

	free(im->scale);

	im->im_jpeg=(short*)malloc(IM_SIZE*sizeof(short));

	// V

	im_nhw=(short*)im->im_jpeg;
	im_nhw2=(short*)im->im_nhw3;

	for (j=0,count=1;j<(IM_DIM);)
	{
		for (i=0;i<(IM_DIM>>1);i++)
		{
			im_nhw[j]=im_nhw2[count];
			im_nhw[j+1]=im_nhw2[count+2];
			im_nhw[j+2]=im_nhw2[count+4];
			im_nhw[j+3]=im_nhw2[count+6];
			im_nhw[j+4]=im_nhw2[count+8];
			im_nhw[j+5]=im_nhw2[count+10];
			im_nhw[j+6]=im_nhw2[count+12];
			im_nhw[j+7]=im_nhw2[count+14];
	
			j+=(IM_DIM);
			im_nhw[j+7]=im_nhw2[count+16];
			im_nhw[j+6]=im_nhw2[count+18];
			im_nhw[j+5]=im_nhw2[count+20];
			im_nhw[j+4]=im_nhw2[count+22];
			im_nhw[j+3]=im_nhw2[count+24];
			im_nhw[j+2]=im_nhw2[count+26];
			im_nhw[j+1]=im_nhw2[count+28];
			im_nhw[j]=im_nhw2[count+30];

			j+=(IM_DIM);
			count+=32;
		}

		j-=((IM_SIZE)-8);
	}

	free(im->im_nhw3);

	/*for (i=0;i<(IM_SIZE>>1);i+=(IM_DIM))
	{
		for (scan=i,j=0;j<(IM_DIM>>1);j++,scan++) 
		{
			if (im->im_jpeg[scan]>0) im->im_jpeg[scan]--;
			else if (im->im_jpeg[scan]<0) im->im_jpeg[scan]++;
		}
	}*/

	if (im->setup->quality_setting>LOW5)
	{
		for (i=0,nhw=(IM_SIZE>>2)+(IM_SIZE>>4);i<(IM_SIZE>>2);i+=IM_DIM)
		{
			for (j=0;j<(IM_DIM>>2);j++) 
			{
				im->im_jpeg[j+i]=os->res_comp[nhw++];
			}
		}
	}
	else
	{	
		for (i=0,nhw=(IM_SIZE>>2)+(IM_SIZE>>4);i<(IM_SIZE>>2);i+=IM_DIM)
		{
			for (j=0;j<(IM_DIM>>2);j++) 
			{
				im->im_jpeg[j+i]=os->res_comp[nhw++]+1;
			}
		}

	}
	
	free(os->res_comp);

	exw1+=2;
	i=exw1;

	for (;i<os->exw_Y_end;i+=3)
	{
		if (os->exw_Y[i+1]>=128) {scan=os->exw_Y[i+2]+255;os->exw_Y[i+1]-=128;}
		else {scan=-os->exw_Y[i+2];}

		count=(os->exw_Y[i]<<8)+os->exw_Y[i+1];

		im->im_jpeg[count]=scan;

	}

	free(os->exw_Y);
	im->im_process=(short*)malloc(IM_SIZE*sizeof(short));

	end_transform=0;
	//for (stage=wavelet_order-1;stage>=0;stage--) wavelet_synthesis(im,IM_DIM>>stage,end_transform++,0);

	wavelet_synthesis(im,(IM_DIM>>1),end_transform++,0);

	im_nhw2=(short*)im->im_process;
	im_nhw=(short*)im->im_jpeg;

	for (i=0;i<(IM_SIZE>>1);i+=IM_DIM)
	{
		for (scan=i+(IM_DIM>>1),j=(IM_DIM>>1);j<IM_DIM;j++,scan++)
		{
			if (im_nhw[scan]>5000)
			{
				if (im_nhw[scan]==5005)
				{
					im_nhw2[scan-(IM_DIM>>1)]-=4;im_nhw2[scan-(IM_DIM>>1)+1]-=4;im_nhw[scan]=0;
				}
				else if (im_nhw[scan]==5006)
				{
					im_nhw2[scan-(IM_DIM>>1)]+=4;im_nhw2[scan-(IM_DIM>>1)+1]+=4;im_nhw[scan]=0;
				}
				else if (im_nhw[scan]==5003) 
				{
					im_nhw2[scan-(IM_DIM>>1)]-=6;im_nhw[scan]=0;
				}
				else if (im_nhw[scan]==5004)
				{
					im_nhw2[scan-(IM_DIM>>1)]+=6;im_nhw[scan]=0;
				}
			}
		}
	}


	for (i=(IM_SIZE>>1);i<(IM_SIZE);i+=IM_DIM)
	{
		for (scan=i,j=0;j<(IM_DIM);j++,scan++)
		{
			if (im_nhw[scan]>5000)
			{
				if (im_nhw[scan]==5005)
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]-=4;im_nhw2[scan-(IM_SIZE>>1)+1]-=4;im_nhw[scan]=0;
					}
					else
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]-=4;im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)+1]-=4;im_nhw[scan]=0;
					}
				}
				else if (im_nhw[scan]==5006)
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]+=4;im_nhw2[scan-(IM_SIZE>>1)+1]+=4;im_nhw[scan]=0;
					}
					else
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]+=4;im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)+1]+=4;im_nhw[scan]=0;
					}
				}
				else if (im_nhw[scan]==5003) 
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]-=6;im_nhw[scan]=0;
					}
					else
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]-=6;im_nhw[scan]=0;
					}
				}
				else if (im_nhw[scan]==5004)
				{
					if (j<(IM_DIM>>1))
					{
						im_nhw2[scan-(IM_SIZE>>1)]+=6;im_nhw[scan]=0;
					}
					else 
					{
						im_nhw2[scan-(IM_SIZE>>1)-(IM_DIM>>1)]+=6;im_nhw[scan]=0;
					}
				}
			}
		}
	}

	for (i=0;i<(IM_DIM>>1);i++,im_nhw+=(IM_DIM))
	{
		for (scan=i,j=0;j<(IM_DIM>>1);j++,scan+=(IM_DIM)) im_nhw[j]=im_nhw2[scan];
	}

	wavelet_synthesis(im,IM_DIM,end_transform,0);

	free(im->im_jpeg);

	im_nhw=(short*)im->im_process;
	
	if (im->setup->quality_setting<=LOW6) count=35;
	else count=60;

	for (i=IM_DIM;i<IM_SIZE-IM_DIM;i+=(IM_DIM))
	{
		for (scan=i+1,j=1;j<(IM_DIM-1);j++,scan++)
		{
			res	   =   (im_nhw[scan]<<3) -
						im_nhw[scan-1]-im_nhw[scan+1]-
						im_nhw[scan-(IM_DIM)]-im_nhw[scan+(IM_DIM)]-
						im_nhw[scan-(IM_DIM+1)]-im_nhw[scan+(IM_DIM-1)]-
						im_nhw[scan-(IM_DIM-1)]-im_nhw[scan+(IM_DIM+1)];

			if (abs(res)>count)
			{
				if (res>0)
				{
					if (res>160) im_nhw[scan]+=3;
					else if (res>count) im_nhw[scan]+=2;
				}
				else 
				{
					if (res<-160) im_nhw[scan]-=3;
					else if (res<-count) im_nhw[scan]-=2;
				}
			}
		}
	}

	for (i=0;i<IM_SIZE;i++) 
	{
		if ((im_nhw[i]>>8)!=0) 
		{
			if (im_nhw[i]<0) im_nhw[i]=0;
			else if (im_nhw[i]>255) im_nhw[i]=255;
		}
	}

	im->scale=(unsigned char*)malloc(2*IM_SIZE*sizeof(char));
	nhw_scale=(unsigned char*)im->scale;

	/*for (j=0;j<IM_DIM;j++)
	{
		for (i=0;i<(IM_SIZE-IM_DIM);i+=(IM_DIM))
		{
			im->scale[j+(2*i)]=im->im_process[j+i];
			im->scale[j+(2*i)+IM_DIM]=((im->im_process[j+i]+im->im_process[j+i+IM_DIM]+1)>>1);
		}

		im->scale[j+(2*IM_SIZE-2*IM_DIM)]=im->im_process[j+(IM_SIZE-IM_DIM)];
		im->scale[j+(2*IM_SIZE-IM_DIM)]=im->im_process[j+(IM_SIZE-IM_DIM)];

	}*/
	// faster version, row by row (same results as column by column, cache-friendly)
	if (nt1->tile_number==1 || nt1->tile_number==3)
	{
		width_chr420 = ((nt1->width&511)>>1)+1;
		
		if (width_chr420>IM_DIM) width_chr420 = IM_DIM;
		
		height_chr420 = (IM_SIZE-IM_DIM);
	}
	else if (nt1->tile_number==2)
	{
		height_chr420 = (((nt1->height&511)>>1)+1)*IM_DIM;
		
		if (height_chr420>(IM_SIZE-IM_DIM)) height_chr420 = (IM_SIZE-IM_DIM);
		
		width_chr420 = IM_DIM;
	}
	else
	{
		width_chr420 = IM_DIM;
		
		height_chr420 = (IM_SIZE-IM_DIM);
	}
	
	for (count=0,stage=0,i=0;i<height_chr420;i+=IM_DIM)
	{
		for (j=0,count=i,stage=(2*i);j<width_chr420;j++,stage++,count++)
		{
			nhw_scale[stage]=(im_nhw[count]);
			nhw_scale[stage+IM_DIM]=((im_nhw[count]+im_nhw[count+IM_DIM]+1)>>1);
		}
	}

	if (height_chr420>=(IM_SIZE-IM_DIM))
	{
		for (j=0;j<width_chr420;j++)
		{
			nhw_scale[j+(2*IM_SIZE-2*IM_DIM)]=im_nhw[j+(IM_SIZE-IM_DIM)];
			nhw_scale[j+(2*IM_SIZE-IM_DIM)]=im_nhw[j+(IM_SIZE-IM_DIM)];
		}
	}

	free(im->im_process);
	im->im_bufferV=(unsigned char*)malloc(4*IM_SIZE*sizeof(char));
	nhw_chr=(unsigned char*)im->im_bufferV;

	/*for (i=0,e=0;i<(4*IM_SIZE);i+=(IM_DIM*2),e+=IM_DIM)
	{
		for (j=0;j<IM_DIM-1;j++)
		{
			im->im_bufferU[(j*2)+i]=im->scale[j+e];
			im->im_bufferU[(j*2)+1+i]=(im->scale[j+e]+im->scale[j+e+1]+1)>>1;
		}

		im->im_bufferU[(IM_DIM*2)-2+i]=im->scale[IM_DIM-1+e];
		im->im_bufferU[(IM_DIM*2)-1+i]=im->scale[IM_DIM-1+e];
	}*/

	//faster version
	if (nt1->tile_number==1 || nt1->tile_number==3)
	{
		width_chr420 = ((nt1->width&511)>>1)+1;
		
		if (width_chr420>(IM_DIM-1)) width_chr420 = IM_DIM-1;
		
		height_chr420 = (4*IM_SIZE);
	}
	else if (nt1->tile_number==2)
	{
		height_chr420 = (nt1->height&511)*2*IM_DIM;
		
		if (height_chr420>(4*IM_SIZE)) height_chr420 = (4*IM_SIZE);
		
		width_chr420 = IM_DIM-1;
	}
	else
	{
		width_chr420 = IM_DIM-1;
		
		height_chr420 = (4*IM_SIZE);
	}

	//faster version
	for (i=0,res=0;i<height_chr420;i+=(IM_DIM*2),res+=IM_DIM)
	{
		for (j=0,stage=res,count=i;j<width_chr420;j++,stage++) 
		{
			nhw_chr[count++]=nhw_scale[stage];
			nhw_chr[count++]=(nhw_scale[stage]+nhw_scale[stage+1]+1)>>1;
		}

		im->im_bufferV[count++]=nhw_scale[stage];
		im->im_bufferV[count]=nhw_scale[stage];
	}

	free(im->scale);

}

int parse_file(image_buffer *imd,decode_state *os,ntile *nt1,FILE *compressed_file)
{
	int i,j,ch,e,a=0,mem,run,nhw,size,size2,t1,t2,t3,res_ch_len=0;
	char uv_small_dc_offset[8][2]={{0,4},{0,-4},{4,0},{-4,0},{4,4},{4,-4},{-4,4},{-4,-4}};
	unsigned char *Y_comp, *res_comp, *res2, *res3, *res4, *res5;

	imd->setup=(codec_setup*)malloc(sizeof(codec_setup));

	fread(&imd->setup->RES_HIGH,1,1,compressed_file);
	fread(&imd->setup->RES_LOW,1,1,compressed_file);
	fread(&imd->setup->quality_setting,1,1,compressed_file);
	fread(&nt1->tile_number,1,1,compressed_file);
	
	if (imd->setup->quality_setting>=NORM && !nt1->first_tile) init_color_tables();

	imd->setup->colorspace=YUV;
	imd->setup->wavelet_type=WVLTS_53;
	imd->setup->wvlts_order=2;

	//if (imd->setup->quality_setting<=LOW5) fread(&os->Y_res_comp,2,1,compressed_file);
	fread(&os->d_size_tree1,2,1,compressed_file);
	fread(&os->d_size_tree2,2,1,compressed_file);
	fread(&os->d_size_data1,4,1,compressed_file);
	fread(&os->d_size_data2,4,1,compressed_file);
	fread(&os->tree_end,2,1,compressed_file);
	fread(&os->exw_Y_end,2,1,compressed_file);
	if (imd->setup->quality_setting>LOW8) fread(&os->nhw_res1_len,2,1,compressed_file);

	if (imd->setup->quality_setting>=LOW1)
	{
		fread(&os->nhw_res3_len,2,1,compressed_file);
		fread(&os->nhw_res3_bit_len,2,1,compressed_file);
	}
			
	if (imd->setup->quality_setting>LOW3)
	{
		fread(&os->nhw_res4_len,2,1,compressed_file);
	}

	if (imd->setup->quality_setting>LOW8) fread(&os->nhw_res1_bit_len,2,1,compressed_file);

	if (imd->setup->quality_setting>=HIGH1)
	{
		fread(&os->nhw_res5_len,2,1,compressed_file);
		fread(&os->nhw_res5_bit_len,2,1,compressed_file);

		os->nhw_res5=(unsigned char*)calloc(os->nhw_res5_len+1,sizeof(char));
		os->nhw_res5_bit=(unsigned char*)malloc(os->nhw_res5_bit_len*sizeof(char));
		os->nhw_res5_word=(unsigned char*)malloc(os->nhw_res5_bit_len*sizeof(char));
	}

	if (imd->setup->quality_setting>HIGH1)
	{
		fread(&os->nhw_res6_len,4,1,compressed_file);
		fread(&os->nhw_res6_bit_len,2,1,compressed_file);
		fread(&os->nhw_char_res1_len,2,1,compressed_file);

		os->nhw_res6=(unsigned char*)calloc((size_t)os->nhw_res6_len+1,sizeof(char));
		os->nhw_res6_bit=(unsigned char*)malloc(os->nhw_res6_bit_len*sizeof(char));
		os->nhw_res6_word=(unsigned char*)malloc(os->nhw_res6_bit_len*sizeof(char));
		os->nhw_char_res1=(unsigned short*)malloc(os->nhw_char_res1_len*sizeof(short));

		if (imd->setup->quality_setting>HIGH2)
		{
			fread(&os->qsetting3_len,2,1,compressed_file);
			os->high_qsetting3=(unsigned int*)malloc(os->qsetting3_len*sizeof(int));
		}
	}

	fread(&os->nhw_select1,2,1,compressed_file);
	fread(&os->nhw_select2,2,1,compressed_file);
	
	if (imd->setup->quality_setting>LOW5)
	{
		fread(&os->highres_comp_len,2,1,compressed_file);
	}
	
	fread(&os->end_ch_res,2,1,compressed_file);
	fread(&os->end_ch_res2,2,1,compressed_file);

	os->res_comp=(unsigned char*)malloc((96*IM_DIM+1)*sizeof(char));
	os->d_tree1=(unsigned char*)calloc(os->d_size_tree1,sizeof(char));
	os->d_tree2=(unsigned char*)calloc(os->d_size_tree2,sizeof(char));
	os->exw_Y=(unsigned char*)malloc(os->exw_Y_end*sizeof(char));
	
	if (imd->setup->quality_setting>LOW8)
	{
		os->nhw_res1=(unsigned char*)calloc(os->nhw_res1_len+1,sizeof(char));
		os->nhw_res1_bit=(unsigned char*)malloc(os->nhw_res1_bit_len*sizeof(char));
		os->nhw_res1_word=(unsigned char*)malloc(os->nhw_res1_bit_len*sizeof(char));
	}

	if (imd->setup->quality_setting>=LOW1)
	{
		os->nhw_res3=(unsigned char*)calloc(os->nhw_res3_len+1,sizeof(char));
		os->nhw_res3_bit=(unsigned char*)malloc(os->nhw_res3_bit_len*sizeof(char));
		os->nhw_res3_word=(unsigned char*)malloc((os->nhw_res3_bit_len<<1)*sizeof(char));
	}

	if (imd->setup->quality_setting>LOW3)
	{
		os->nhw_res4=(unsigned char*)malloc(os->nhw_res4_len*sizeof(char));
	}

	os->nhw_select_word1=(unsigned char*)malloc(os->nhw_select1*sizeof(char));
	os->nhw_select_word2=(unsigned char*)malloc(os->nhw_select2*sizeof(char));

	if (imd->setup->quality_setting>LOW5)
	{
		os->res_U_64=(unsigned char*)malloc((IM_DIM<<1)*sizeof(char));
		os->res_V_64=(unsigned char*)malloc((IM_DIM<<1)*sizeof(char));
		os->highres_comp=(unsigned char*)malloc(os->highres_comp_len*sizeof(char));
	}

	
	res4=(unsigned char*)malloc(os->end_ch_res*sizeof(char));
	res5=(unsigned char*)malloc(os->end_ch_res2*sizeof(char));
	
	/* +1 zeroed word: the bitstream reader peeks one word past the end */
	os->packet1=(unsigned int*)calloc(os->d_size_data1+1,sizeof(int));
	os->packet2=(unsigned int*)calloc((os->d_size_data2-os->d_size_data1)+1,sizeof(int));

	// COMPRESSED FILE DATA
	fread(os->d_tree1,os->d_size_tree1,1,compressed_file);
	fread(os->d_tree2,os->d_size_tree2,1,compressed_file);
	fread(os->exw_Y,os->exw_Y_end,1,compressed_file);
	
	if (imd->setup->quality_setting>LOW8)
	{
		fread(os->nhw_res1,os->nhw_res1_len,1,compressed_file);
		fread(os->nhw_res1_bit,os->nhw_res1_bit_len,1,compressed_file);
		fread(os->nhw_res1_word,os->nhw_res1_bit_len,1,compressed_file);
	}

	if (imd->setup->quality_setting>LOW3)
	{
		fread(os->nhw_res4,os->nhw_res4_len,1,compressed_file);
	}

	if (imd->setup->quality_setting>=LOW1)
	{
		fread(os->nhw_res3,os->nhw_res3_len,1,compressed_file);
		fread(os->nhw_res3_bit,os->nhw_res3_bit_len,1,compressed_file);
		fread(os->nhw_res3_word,(os->nhw_res3_bit_len<<1),1,compressed_file);
	}

	if (imd->setup->quality_setting>=HIGH1)
	{
		fread(os->nhw_res5,os->nhw_res5_len,1,compressed_file);
		fread(os->nhw_res5_bit,os->nhw_res5_bit_len,1,compressed_file);
		fread(os->nhw_res5_word,os->nhw_res5_bit_len,1,compressed_file);
	}

	if (imd->setup->quality_setting>HIGH1)
	{
		fread(os->nhw_res6,os->nhw_res6_len,1,compressed_file);
		fread(os->nhw_res6_bit,os->nhw_res6_bit_len,1,compressed_file);
		fread(os->nhw_res6_word,os->nhw_res6_bit_len,1,compressed_file);
		fread(os->nhw_char_res1,os->nhw_char_res1_len,2,compressed_file);

		if (imd->setup->quality_setting>HIGH2)
		{
			fread(os->high_qsetting3,os->qsetting3_len,4,compressed_file);
		}
	}

	fread(os->nhw_select_word1,os->nhw_select1,1,compressed_file);
	fread(os->nhw_select_word2,os->nhw_select2,1,compressed_file);

	if (imd->setup->quality_setting>LOW5)
	{
		fread(os->res_U_64,(IM_DIM<<1),1,compressed_file);
		fread(os->res_V_64,(IM_DIM<<1),1,compressed_file);
		fread(os->highres_comp,os->highres_comp_len,1,compressed_file);
	}

	fread(res4,os->end_ch_res,1,compressed_file);
	fread(res5,os->end_ch_res2,1,compressed_file);
	fread(os->packet1,os->d_size_data1*4,1,compressed_file);
	fread(os->packet2,(os->d_size_data2-os->d_size_data1)*4,1,compressed_file);
	
	if (((imd->setup->RES_LOW>>5)&1)==1) 
	{
		ch = 1;
		imd->setup->RES_LOW -= 32;
	}
	else ch = 0;
	
	if (imd->setup->quality_setting>LOW5 || (imd->setup->RES_HIGH&3)==2)
	{
		e = fpaq_decompress(res4, os->end_ch_res, ch, &os->res_ch, &os->end_ch_res);
		
		if (e!=0) exit(-1);
		res_ch_len = os->end_ch_res;
	}
	else
	{
		e = fpaq_decompress(res4, os->end_ch_res, ch, &res3, &os->end_ch_res);
		
		if (e!=0) exit(-1);
	}
	
	if ((imd->setup->RES_LOW&127)==64)
	{
		e = fpaq_decompress(res5, os->end_ch_res2, 0, &os->res_ch2, &os->end_ch_res2);
		
		imd->setup->RES_LOW -= 64;
	}
	else
	{
		e = fpaq_decompress(res5, os->end_ch_res2, 1, &os->res_ch2, &os->end_ch_res2);
	}
		
	if (e!=0) exit(-1);
	
	free(res4);
	free(res5);
	
	size = (IM_SIZE>>2);
	
	if (nt1->tile_number==1 || nt1->tile_number==3)
	{		
		t2 = nt1->width&511;
		
		t3 = (t2>>2)+2;
		
		size = (t3*(IM_DIM>>1));
		
		if (size>(IM_SIZE>>2)) size = (IM_SIZE>>2);
		
		//printf("t2 = %d  t3 = %d\n", t2,t3);
	}
	else if (nt1->tile_number==2)
	{
		t2 = nt1->height&511;
		
		t3 = (t2>>2)+2;
		
		size = (t3*(IM_DIM>>1));
		
		if (size>(IM_SIZE>>2)) size = (IM_SIZE>>2);
		
		//printf("t2 = %d  t3 = %d\n", t2,t3);
	}

	if ((imd->setup->RES_HIGH&3)==1) goto L6; 
	if ((imd->setup->RES_HIGH&3)==2) goto L8;
	
	if (imd->setup->quality_setting<=LOW5)
	{
		
	res_comp = (unsigned char*)malloc((IM_SIZE>>2)*sizeof(char));
	
	res_comp[0] = res3[0];
	
	for (i=1,j=1;i<os->end_ch_res;i++)
	{
		if (res3[i]==60) 
		{
			res_comp[j++] = res3[i+1];
			res_comp[j++] = res3[i+1];
			res_comp[j++] = res3[i+1];
				
			i++;
		}
		else res_comp[j++] = res3[i];
	}

	os->res_ch = (unsigned char*)malloc(j*sizeof(char));
	res_ch_len = j;
	
	for (i=0;i<j;i++) os->res_ch[i] = res_comp[i];
	
	free(res_comp);
	free(res3);
	
	}
	
	os->res_comp[0]=(res_ch_len>0)?os->res_ch[0]:0;

	for (j=1,i=1,a=0,mem=0;j<size && i<res_ch_len;i++)
	{
		if (os->res_ch[i]>=128)
		{
			if (imd->setup->quality_setting>LOW5) os->res_comp[j++]=(a<(int)os->highres_comp_len)?os->highres_comp[a++]:0;
			os->res_comp[j++]=((os->res_ch[i]-128)<<1);
		}
		else
		{
			if (os->res_ch[i]<16)
			{
				run=(os->res_ch[i]>>3)&1;
				nhw=os->res_comp[j-1];
				for (e=0;e<(run+2);e++) os->res_comp[j++]=nhw;
				if ((os->res_ch[i]&7)==0) continue;
				else if ((os->res_ch[i]&7)==1) {os->res_comp[j]=os->res_comp[j-1]+2;j++;}
				else if ((os->res_ch[i]&7)==2) 
				{
					os->res_comp[j]=os->res_comp[j-1]+2;j++;
					os->res_comp[j]=os->res_comp[j-1]-2;j++;
				}
				else if ((os->res_ch[i]&7)==3) 
				{
					os->res_comp[j]=os->res_comp[j-1]+2;j++;
					os->res_comp[j]=os->res_comp[j-1];j++;
					//os->res_comp[j]=os->res_comp[j-1];j++;
				}
				else if ((os->res_ch[i]&7)==4) 
				{
					os->res_comp[j]=os->res_comp[j-1]-2;j++;
					os->res_comp[j]=os->res_comp[j-1]+2;j++;
					//os->res_comp[j]=os->res_comp[j-1];j++;
				}
				else if ((os->res_ch[i]&7)==5) 
				{
					os->res_comp[j]=os->res_comp[j-1]-2;j++;
					os->res_comp[j]=os->res_comp[j-1];j++;
				}
				else if ((os->res_ch[i]&7)==6) 
				{
					os->res_comp[j]=os->res_comp[j-1]-2;j++;
				}
				else if ((os->res_ch[i]&7)==7) 
				{
					os->res_comp[j]=os->res_comp[j-1]+4;j++;
				}
			}
			else if (os->res_ch[i]<32)
			{
				if (os->res_ch[i]>=24)
				{
					os->res_comp[j]=os->res_comp[j-1]+4;
					j++;

					ch = ((os->res_ch[i])&7);
					ch <<=1;
					os->res_comp[j]= (ch-8)+ os->res_comp[j-1];
					j++;
				}
				else
				{
					os->res_comp[j]=os->res_comp[j-1]+2;
					j++;

					ch = ((os->res_ch[i])&7);
					ch <<=1;
					os->res_comp[j]= (ch-8)+ os->res_comp[j-1];
					j++;
				}
			}
			else if (os->res_ch[i]<64)
			{
				os->res_ch[i]-=32;
				ch = (os->res_ch[i])>>3;
				ch <<=1;
				os->res_comp[j]= (ch-6)+ os->res_comp[j-1];
				j++;

				ch = ((os->res_ch[i])&7);
				ch <<=1;
				os->res_comp[j]= (ch-8)+ os->res_comp[j-1];
				j++;
			}
			else
			{
				os->res_ch[i]-=64;
				ch = ((os->res_ch[i])>>1)&31;
				ch <<=1;
				os->res_comp[j]= (ch-32)+ os->res_comp[j-1];
				j++;

				ch = ((os->res_ch[i])&1);
				ch<<=3;
				i++;
				if (i>=res_ch_len) break;
				ch |= ((os->res_ch[i])>>5);
				ch <<=1;
				os->res_comp[j]= (ch-16)+ os->res_comp[j-1];
				j++;
				
				ch = ((os->res_ch[i])&31);
				ch <<=1;
				os->res_comp[j]= (ch-32)+ os->res_comp[j-1];
				j++;
			}
		}
	}

	goto L7;

L6: 
	if (imd->setup->quality_setting<=LOW5)
	{
		
	res_comp = (unsigned char*)malloc((IM_SIZE>>2)*sizeof(char));
	
	res_comp[0] = res3[0];
	
	for (i=1,j=1;i<os->end_ch_res;i++)
	{
		if (res3[i]==52) 
		{
			res_comp[j++] = res3[i+1];
			res_comp[j++] = res3[i+1];
			res_comp[j++] = res3[i+1];
				
			i++;
		}
		else res_comp[j++] = res3[i];
	}

	os->res_ch = (unsigned char*)malloc(j*sizeof(char));
	res_ch_len = j;
	
	for (i=0;i<j;i++) os->res_ch[i] = res_comp[i];
	
	free(res_comp);
	free(res3);
	
	}
	
	os->res_comp[0]=(res_ch_len>0)?os->res_ch[0]:0;
	
	for (j=1,i=1,a=0;j<size && i<res_ch_len;i++)
	{
		if (os->res_ch[i]>=128)
		{
			if (imd->setup->quality_setting>LOW5) os->res_comp[j++]=(a<(int)os->highres_comp_len)?os->highres_comp[a++]:0;
			os->res_comp[j++]=((os->res_ch[i]-128)<<1);
		}
		else
		{
			if (os->res_ch[i]<32)
			{
				run=(os->res_ch[i]>>2)&7;
				nhw=os->res_comp[j-1];
				for (e=0;e<(run+2);e++) os->res_comp[j++]=nhw;
				if ((os->res_ch[i]&3)==0) continue;
				else if ((os->res_ch[i]&3)==1) {os->res_comp[j]=os->res_comp[j-1]+2;j++;}
				else if ((os->res_ch[i]&3)==2) {os->res_comp[j]=os->res_comp[j-1]-2;j++;}
				else if ((os->res_ch[i]&3)==3) {os->res_comp[j]=os->res_comp[j-1];j++;}
			}
			else if (os->res_ch[i]<64)
			{
				os->res_ch[i]-=32;
				ch = (os->res_ch[i])>>3;
				ch <<=1;
				os->res_comp[j]= (ch-4)+ os->res_comp[j-1];
				j++;

				ch = ((os->res_ch[i])&7);
				ch <<=1;
				os->res_comp[j]= (ch-8)+ os->res_comp[j-1];
				j++;
			}
			else
			{
				os->res_ch[i]-=64;
				ch = ((os->res_ch[i])>>1)&31;
				ch <<=1;
				os->res_comp[j]= (ch-32)+ os->res_comp[j-1];
				j++;

				ch = ((os->res_ch[i])&1);
				ch<<=3;
				i++;
				if (i>=res_ch_len) break;
				ch |= ((os->res_ch[i])>>5);
				ch <<=1;
				os->res_comp[j]= (ch-16)+ os->res_comp[j-1];
				j++;
				
				ch = ((os->res_ch[i])&31);
				ch <<=1;
				os->res_comp[j]= (ch-32)+ os->res_comp[j-1];
				j++;
			}
		}
	}

	goto L7;

L8: 
	os->res_comp[0]=(res_ch_len>0)?os->res_ch[0]:0;
	
	for (j=1,i=1,a=0;j<size && i<res_ch_len;i++)
	{
		if (os->res_ch[i]>=128)
		{
			if (imd->setup->quality_setting>LOW5) os->res_comp[j++]=(a<(int)os->highres_comp_len)?os->highres_comp[a++]:0;
			os->res_comp[j++]=((os->res_ch[i]-128)<<1);
		}
		else
		{
			if (os->res_ch[i]<64)
			{
				run=os->res_ch[i]&63;
				nhw=os->res_comp[j-1];
				for (e=0;e<(run+2);e++) os->res_comp[j++]=nhw;
			}
			else
			{
				os->res_ch[i]-=64;
				ch = ((os->res_ch[i])>>1)&31;
				ch <<=1;
				os->res_comp[j]= (ch-32)+ os->res_comp[j-1];
				j++;

				ch = ((os->res_ch[i])&1);
				ch<<=3;
				i++;
				if (i>=res_ch_len) break;
				ch |= ((os->res_ch[i])>>5);
				ch <<=1;
				os->res_comp[j]= (ch-16)+ os->res_comp[j-1];
				j++;
				
				ch = ((os->res_ch[i])&31);
				ch <<=1;
				os->res_comp[j]= (ch-32)+ os->res_comp[j-1];
				j++;
			}
		}
	}

L7:	//printf("j= %d size = %d\n",j,size);
	//printf("i= %d\n",i);

	if (j<(IM_SIZE>>2))
	{	
		for (;j<(IM_SIZE>>2);j++) os->res_comp[j] = 128;
	}
	
	Y_comp = (unsigned char*)malloc((IM_SIZE>>2)*sizeof(char));
	
	for (a=0;a<(IM_SIZE>>2);a++) 
	{
		Y_comp[a] = os->res_comp[a];
	}
	
	for (a=(IM_DIM>>1);a<(IM_SIZE>>2);a+=(IM_DIM))
	{
		for (j=(IM_DIM>>1)-1,e=0;j>=0;j--,e++)
		{
			os->res_comp[a+j] = Y_comp[a+e];
		}
	}
	
	if (nt1->tile_number==2)
	{
		for (ch=0;ch<(IM_SIZE>>2);ch++) Y_comp[ch] = os->res_comp[ch];
	
		for (ch=0;ch<(IM_DIM>>1);ch++)
		{
			for (j=0;j<(IM_DIM>>1);j++)
			{
				os->res_comp[ch*(IM_DIM>>1) + j] = Y_comp[j*(IM_DIM>>1) + ch];
			}
		}
	}
	
	free(Y_comp);
	
	i = 0;

	os->res_comp[(IM_SIZE>>2)]=os->res_ch2[i++];

	if (imd->setup->quality_setting>LOW5) free(os->highres_comp);
	
	//printf("%d\n",imd->setup->RES_HIGH);
	
	if (imd->setup->RES_LOW>60) goto L18;

	for (j=((IM_SIZE>>2)+1);j<((IM_SIZE>>2)+(IM_SIZE>>3));i++)
	{
		if (os->res_ch2[i]>=192)
		{
			os->res_ch2[i]-=192;

			ch = (os->res_ch2[i])>>2;
			os->res_comp[j]= uv_small_dc_offset[ch][0]+ os->res_comp[j-1];
			j++;
			os->res_comp[j]= uv_small_dc_offset[ch][1]+ os->res_comp[j-1];
			j++;

			ch=os->res_ch2[i]&3;

			if (!ch)
			{
				os->res_comp[j]=os->res_comp[j-1];j++;
			}
			else if (ch==1)
			{
				os->res_comp[j]=os->res_comp[j-1]+4;j++;
			}
			else if (ch==2)
			{
				os->res_comp[j]=os->res_comp[j-1]-4;j++;
			}
			else
			{
				os->res_comp[j]=os->res_comp[j-1]+8;j++;
			}
		}
		else if (os->res_ch2[i]>=128)
		{
			os->res_comp[j++]=(os->res_ch2[i]-128)<<2;
		}
		else
		{
			if (os->res_ch2[i]>=64)
			{
				run=(os->res_ch2[i]>>3)&7;
				nhw=os->res_comp[j-1];
				if (run==7)
				{
					run=(os->res_ch2[i]&7)+7;
					for (e=0;e<(run+2);e++) os->res_comp[j++]=nhw;
				}
				else
				{
					for (e=0;e<(run+2);e++) os->res_comp[j++]=nhw;
					if ((os->res_ch2[i]&7)==0) continue;
					else if ((os->res_ch2[i]&7)==1) {os->res_comp[j]=os->res_comp[j-1]+4;j++;}
					else if ((os->res_ch2[i]&7)==2) 
					{
						os->res_comp[j]=os->res_comp[j-1]+4;j++;
						os->res_comp[j]=os->res_comp[j-1]-4;j++;
					}
					else if ((os->res_ch2[i]&7)==3) 
					{
						os->res_comp[j]=os->res_comp[j-1]+4;j++;
						os->res_comp[j]=os->res_comp[j-1]-4;j++;
						os->res_comp[j]=os->res_comp[j-1];j++;
					}
					else if ((os->res_ch2[i]&7)==4) 
					{
						os->res_comp[j]=os->res_comp[j-1]-4;j++;
						os->res_comp[j]=os->res_comp[j-1]+4;j++;
						os->res_comp[j]=os->res_comp[j-1];j++;
					}
					else if ((os->res_ch2[i]&7)==5) 
					{
						os->res_comp[j]=os->res_comp[j-1]-4;j++;
						os->res_comp[j]=os->res_comp[j-1]+4;j++;
					}
					else if ((os->res_ch2[i]&7)==6) 
					{
						os->res_comp[j]=os->res_comp[j-1]-4;j++;
					}
					else if ((os->res_ch2[i]&7)==7) 
					{
						os->res_comp[j]=os->res_comp[j-1]+8;j++;
					}
				}
			}
			else
			{
				ch = (os->res_ch2[i])>>3;
				ch <<=2;
				os->res_comp[j]= (ch-16)+ os->res_comp[j-1];
				j++;

				ch = ((os->res_ch2[i])&7);
				ch <<=2;
				os->res_comp[j]= (ch-16)+ os->res_comp[j-1];
				j++;
			}
		}
	}
	
	goto L19;
	
L18:
		for (j=((IM_SIZE>>2)+1);j<((IM_SIZE>>2)+(IM_SIZE>>3));i++)
		{
			if (os->res_ch2[i]>=192)
			{
				os->res_comp[j++]=(os->res_ch2[i]-192)<<2;
			}
			else if (os->res_ch2[i]>=128)
			{
				os->res_ch2[i] -= 128;
				
				ch = (os->res_ch2[i])>>3;
				ch <<=2;
				os->res_comp[j]= (ch-16)+ os->res_comp[j-1];
				j++;

				ch = ((os->res_ch2[i])&7);
				ch <<=2;
				os->res_comp[j]= (ch-16)+ os->res_comp[j-1];
				j++;
			}
			else
			{
				nhw=os->res_comp[j-1];
				
				run= os->res_ch2[i]+2;
				for (e=0;e<run;e++) os->res_comp[j++]=nhw;
			}
			
		}

L19:
	free(os->res_ch);
	free(os->res_ch2);

	if (imd->setup->quality_setting>LOW5)
	{
	for (i=0,e=(IM_SIZE>>2);i<(IM_DIM<<1);i++)
	{
		ch=(os->res_U_64[i]>>7);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_U_64[i]>>6)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_U_64[i]>>5)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_U_64[i]>>4)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_U_64[i]>>3)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_U_64[i]>>2)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_U_64[i]>>1)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_U_64[i])&1);os->res_comp[e++]+=(ch<<1);
	}

	free(os->res_U_64);

	for (i=0,e=((IM_SIZE>>2)+(IM_SIZE>>4));i<(IM_DIM<<1);i++)
	{
		ch=(os->res_V_64[i]>>7);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_V_64[i]>>6)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_V_64[i]>>5)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_V_64[i]>>4)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_V_64[i]>>3)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_V_64[i]>>2)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_V_64[i]>>1)&1);os->res_comp[e++]+=(ch<<1);

		ch=((os->res_V_64[i])&1);os->res_comp[e++]+=(ch<<1);
	}

	free(os->res_V_64);
	}

	// IMAGE MEMORY ALLOCATION FOR DECODING
	imd->im_process=(short*)calloc(4*IM_SIZE,sizeof(short));

	return(imd->setup->wvlts_order);
}

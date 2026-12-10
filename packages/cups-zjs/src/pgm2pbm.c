/*
 * pgm2pbm —— 8 位灰度 PGM(P5) → 1 位 PBM(P4)，给 CUPS 的「灰度 / 黑白」两档用
 *
 * 为什么要它：
 *   LJ1018/1020/1022 只吃 1 位点阵。mutool -F pbm 直接出 1 位图，内部就是
 *   硬阈值（<128 变黑），照片的中间调全丢，打出来是一块块死黑。
 *   这里先把 mutool 的 8 位灰阶接过来，再按用户选的档位做：
 *     -d fs   Floyd–Steinberg 误差扩散（默认，照片/渐变，灰阶层次最接近原图）
 *     -d th   硬阈值（-t 可调，默认 128；纯文字/线条最锐利，不会有抖动噪点）
 *
 * 用法：pgm2pbm [-d fs|th] [-t 128] < in.pgm > out.pbm
 * 只认 P5（二进制）单通道、maxval 255；头部注释行会被跳过。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_pgm_header(FILE *f, int *w, int *h, int *maxv)
{
	int n = 0, v;
	int vals[3];
	int c;

	if (fgetc(f) != 'P' || fgetc(f) != '5')
		return -1;
	while (n < 3) {
		c = fgetc(f);
		if (c == EOF)
			return -1;
		if (c == '#') {                 /* 注释到行尾 */
			while (c != '\n' && c != EOF)
				c = fgetc(f);
			continue;
		}
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
			continue;
		v = 0;
		while (c >= '0' && c <= '9') {
			v = v * 10 + (c - '0');
			c = fgetc(f);
		}
		vals[n++] = v;
	}
	*w = vals[0];
	*h = vals[1];
	*maxv = vals[2];
	return (*w > 0 && *h > 0 && *maxv > 0) ? 0 : -1;
}

int main(int argc, char **argv)
{
	int mode = 0;                   /* 0 = fs, 1 = 阈值 */
	int thr = 128;
	int i, w, h, maxv, x, y, rc = 0;
	unsigned char *row = NULL;
	unsigned char *out = NULL;
	float *cur = NULL, *nxt = NULL;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-d") && i + 1 < argc) {
			i++;
			if (!strcmp(argv[i], "th"))
				mode = 1;
			else
				mode = 0;
		} else if (!strcmp(argv[i], "-t") && i + 1 < argc) {
			thr = atoi(argv[++i]);
			if (thr < 1) thr = 1;
			if (thr > 254) thr = 254;
		}
	}

	if (read_pgm_header(stdin, &w, &h, &maxv))
		return 2;

	row = malloc((size_t)w);
	out = malloc((size_t)((w + 7) / 8));
	if (!row || !out) { rc = 3; goto done; }

	if (mode == 0) {
		cur = calloc((size_t)w + 2, sizeof(float));
		nxt = calloc((size_t)w + 2, sizeof(float));
		if (!cur || !nxt) { rc = 3; goto done; }
	}

	fprintf(stdout, "P4\n%d %d\n", w, h);

	for (y = 0; y < h; y++) {
		if ((int)fread(row, 1, (size_t)w, stdin) != w) { rc = 4; goto done; }
		memset(out, 0, (size_t)((w + 7) / 8));

		if (mode == 1 || maxv == 1) {
			int t = (maxv == 1) ? 1 : thr;
			for (x = 0; x < w; x++) {
				int v = row[x];
				if (maxv != 255) v = v * 255 / maxv;
				if (v < t)
					out[x >> 3] |= (unsigned char)(0x80 >> (x & 7));
			}
		} else {
			for (x = 0; x < w; x++) {
				float v = (float)row[x];
				float e;
				int black;

				if (maxv != 255) v = v * 255.0f / (float)maxv;
				v += cur[x + 1];
				if (v < 0) v = 0; else if (v > 255) v = 255;
				black = (v < 128.0f);
				if (black)
					out[x >> 3] |= (unsigned char)(0x80 >> (x & 7));
				e = v - (black ? 0.0f : 255.0f);
				/* 7/16 → 右，3/16 5/16 1/16 → 下一行 左中右 */
				cur[x + 2] += e * 0.4375f;
				nxt[x]     += e * 0.1875f;
				nxt[x + 1] += e * 0.3125f;
				nxt[x + 2] += e * 0.0625f;
			}
			{	/* 交换两行误差，清空新的一行 */
				float *t = cur;
				cur = nxt;
				nxt = t;
				memset(nxt, 0, ((size_t)w + 2) * sizeof(float));
			}
		}
		if (fwrite(out, 1, (size_t)((w + 7) / 8), stdout) != (size_t)((w + 7) / 8)) {
			rc = 5;
			goto done;
		}
	}

done:
	free(row); free(out); free(cur); free(nxt);
	if (rc == 0 && fflush(stdout) != 0) rc = 5;
	return rc;
}

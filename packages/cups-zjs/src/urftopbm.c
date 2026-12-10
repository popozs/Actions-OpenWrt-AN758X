/*
 * urftopbm —— Apple Raster (UNIRAST / image/urf) 转 PBM(P4)
 *
 * 为什么需要：iOS 只要在 AirPrint 广播里看到 URF 能力，就可能改发 image/urf
 * 光栅而不是 PDF；CUPS 这边没有 urftopdf（OpenWrt 的 cups-filters 不带），
 * 所以自己解。格式是反向工程出来的，与 urftopdf(qpdf版) 的解码逻辑一致：
 *
 *   文件头:  char magic[8] = "UNIRAST\0"  + u32be page_count
 *   页头  :  32 字节
 *            u8  bpp            (1 / 8 / 24)
 *            u8  colorspace     (8bit灰度 / sRGB24)
 *            u8  duplex
 *            u8  quality
 *            u32 unknown0, unknown1
 *            u32 width          像素
 *            u32 height         像素
 *            u32 dpi
 *            u32 unknown2, unknown3
 *   行编码:  [u8 line_repeat-1][packbits 像素组...] 循环 height 行
 *            code  0..127 : 下一像素重复 code+1 次
 *            code -1..-127: 逐字拷贝 (-code)+1 个像素
 *            code -128    : 本行剩余像素填空（白）
 *
 * 物理尺寸 600dpi 对齐：iOS 若按 300dpi 发，这里 2 倍最近邻放大，
 * 保证打印出来还是原来的物理大小（foo2zjs 侧只按 600dpi 走）。
 *
 * 用法: urftopbm <输出前缀> <urf文件> [目标dpi，默认600]
 * 产物: <前缀>1.pbm <前缀>2.pbm ...  每页同时写 <前缀>N.geo 内容 "宽 高 600"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static uint32_t be32(const unsigned char *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int read_full(FILE *f, unsigned char *buf, size_t n)
{
	return fread(buf, 1, n, f) == n ? 0 : -1;
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "用法: %s <输出前缀> <urf文件> [目标dpi]\n", argv[0]);
		return 2;
	}
	const char *prefix = argv[1];
	const char *path = argv[2];
	int target_dpi = (argc > 3) ? atoi(argv[3]) : 600;
	if (target_dpi <= 0)
		target_dpi = 600;

	FILE *in = fopen(path, "rb");
	if (!in) {
		fprintf(stderr, "打开失败: %s\n", path);
		return 1;
	}

	unsigned char fh[12];
	if (read_full(in, fh, 12) != 0) {
		fprintf(stderr, "文件太短\n");
		return 1;
	}
	if (memcmp(fh, "UNIRAST", 7) != 0) {
		fprintf(stderr, "不是 URF（magic 不符）\n");
		return 1;
	}
	uint32_t pages = be32(fh + 8);
	if (pages == 0 || pages > 9999) {
		fprintf(stderr, "页数异常: %u\n", pages);
		return 1;
	}

	for (uint32_t pg = 0; pg < pages; pg++) {
		unsigned char ph[32];
		if (read_full(in, ph, 32) != 0) {
			fprintf(stderr, "第 %u 页头读取失败\n", pg + 1);
			return 1;
		}
		int bpp = ph[0];
		int w = (int)be32(ph + 12);
		int h = (int)be32(ph + 16);
		int dpi = (int)be32(ph + 20);
		if (dpi <= 0)
			dpi = target_dpi;
		if (bpp != 8 && bpp != 24) {
			fprintf(stderr, "不支持的 bpp=%d\n", bpp);
			return 1;
		}
		if (w <= 0 || h <= 0 || w > 20000 || h > 30000) {
			fprintf(stderr, "页面尺寸异常 %dx%d\n", w, h);
			return 1;
		}

		int bytespp = bpp / 8;          /* 1 或 3 */

		/* 目标分辨率下的宽高（最近邻整数放大，400/300dpi 也能对齐） */
		int scale = (dpi > 0 && target_dpi > dpi) ? (target_dpi / dpi) : 1;
		if (scale < 1)
			scale = 1;
		int ow = w * scale, oh = h * scale;

		unsigned char *line = calloc((size_t)w * bytespp + 8, 1);
		unsigned char *out = malloc((size_t)((ow + 7) / 8) * oh);
		if (!line || !out) {
			fprintf(stderr, "内存不足\n");
			return 1;
		}
		memset(out, 0x00, (size_t)((ow + 7) / 8) * oh); /* PBM P4: 1=黑，初始全白(0) */

		int cur = 0;
		while (cur < h) {
			int rc = fgetc(in);
			if (rc == EOF) {
				fprintf(stderr, "第 %u 页第 %d 行：数据提前结束\n", pg + 1, cur);
				return 1;
			}
			int repeat = rc + 1;
			int pos = 0;

			while (pos < w) {
				int code = fgetc(in);
				if (code == EOF) {
					fprintf(stderr, "像素流提前结束\n");
					return 1;
				}
				signed char sc = (signed char)code;
				if (code == 0x80) {           /* -128：剩余填白 */
					memset(line + (size_t)pos * bytespp, 0xFF,
					       (size_t)(w - pos) * bytespp);
					pos = w;
					break;
				} else if (sc >= 0) {         /* 0..127：重复像素 */
					int n = sc + 1;
					if (read_full(in, line + (size_t)pos * bytespp,
						      bytespp) != 0)
						return 1;
					for (int i = 1; i < n && pos + i < w; i++)
						memcpy(line + (size_t)(pos + i) * bytespp,
						       line + (size_t)pos * bytespp,
						       bytespp);
					pos += n;
					if (pos > w)
						pos = w;
				} else {                      /* -1..-127：逐字拷贝 */
					int n = (-sc) + 1;
					for (int i = 0; i < n; i++) {
						if (pos >= w)
							break;
						if (read_full(in, line + (size_t)pos * bytespp,
							      bytespp) != 0)
							return 1;
						pos++;
					}
				}
			}

			/* 灰度阈值化并写目标行（repeat 行直接重复写） */
			for (int r = 0; r < repeat && cur < h; r++, cur++) {
				for (int x = 0; x < w; x++) {
					unsigned char *px = line + (size_t)x * bytespp;
					int gray;
					if (bytespp == 3)
						gray = (px[0] * 30 + px[1] * 59 + px[2] * 11) / 100;
					else
						gray = px[0];
					if (gray >= 128)
						continue;   /* 白，跳过（已初始化白） */
					for (int sy = 0; sy < scale; sy++) {
						unsigned char *orow =
							out + (size_t)(cur * scale + sy) * ((ow + 7) / 8);
						for (int sx = 0; sx < scale; sx++) {
							int ox = x * scale + sx;
							orow[ox >> 3] |= (unsigned char)(0x80 >> (ox & 7));
						}
					}
				}
			}
		}

		char name[4096];
		snprintf(name, sizeof(name), "%s%d.pbm", prefix, pg + 1);
		FILE *o = fopen(name, "wb");
		if (!o) {
			fprintf(stderr, "写失败: %s\n", name);
			return 1;
		}
		fprintf(o, "P4\n%d %d\n", ow, oh);
		fwrite(out, 1, (size_t)((ow + 7) / 8) * oh, o);
		fclose(o);

		snprintf(name, sizeof(name), "%s%d.geo", prefix, pg + 1);
		o = fopen(name, "w");
		if (o) {
			fprintf(o, "%d %d %d", ow, oh, target_dpi);
			fclose(o);
		}
		free(line);
		free(out);
	}

	fclose(in);
	return 0;
}

#!/usr/bin/env python
"""生成 ota_verify_check 的测试密钥与期望值（tools/ota_verify_test_vectors.h）。

用法：.venv/Scripts/python tools/ota_verify_make_keys.py [输出目录]
用 tools/signing 的做法（python ecdsa 0.19.2：NIST256p、sign_deterministic、sha256）现生成
测试密钥对，对一段测试镜像签名。镜像长度故意不是 64 的倍数（640 = 10 块 + 32 字节尾巴），
覆盖 fw_digest_verify 的 (unsigned __int16) 尾块路径。密钥写进输出目录的 test_key.pem，
期望值写成 ota_verify_test_vectors.h（IMAGE / IMAGE_DIGEST / IMAGE_SIGNATURE / TEST_PUB_KEY）。
"""
import hashlib
import os
import sys

from ecdsa import SigningKey, NIST256p

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))

# 测试镜像：640 字节，模式像固件但内容固定
IMAGE = bytes((i * 7 + 0x5A) & 0xFF for i in range(640))

sk = SigningKey.generate(curve=NIST256p)
sig = sk.sign_deterministic(IMAGE, hashfunc=hashlib.sha256)  # SHA-256 + P-256 确定性签名
digest = hashlib.sha256(IMAGE).digest()
vk = sk.get_verifying_key()
pub = vk.to_string()  # X ‖ Y，各 32 字节、大端 —— 与原固件 fotas_pub_key 同格式

with open(os.path.join(OUT, "test_key.pem"), "wb") as f:
    f.write(sk.to_pem())

def c_bytes(data, indent="    "):
    lines = [", ".join(f"0x{b:02X}" for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    return "\n".join(indent + line + "," for line in lines)

with open(os.path.join(OUT, "ota_verify_test_vectors.h"), "w") as f:
    f.write(
        "// 由 tools/ota_verify_make_keys.py 现生成的测试向量（测试密钥在 tools/test_key.pem）。\n"
        "#pragma once\n"
        "#include <stdint.h>\n\n"
        "#define IMAGE_SIZE 640u\n"
        "static const uint8_t IMAGE[640] = {\n" + c_bytes(IMAGE) + "\n};\n\n"
        "static const uint8_t IMAGE_DIGEST[32] = {\n" + c_bytes(digest) + "\n};\n\n"
        "static const uint8_t IMAGE_SIGNATURE[64] = {\n" + c_bytes(sig) + "\n};\n\n"
        "static const uint8_t TEST_PUB_KEY[64] = {\n" + c_bytes(pub) + "\n};\n"
    )

print(f"wrote {os.path.join(OUT, 'test_key.pem')} and ota_verify_test_vectors.h")

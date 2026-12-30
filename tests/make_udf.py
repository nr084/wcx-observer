"""Optional regeneration of the compressed UDF-only test fixture with pycdlib."""
import gzip
import io
from pathlib import Path
import pycdlib

iso = pycdlib.PyCdlib()
iso.new(interchange_level=3, udf="2.60")
iso.add_directory(iso_path="/DIR", udf_path="/УДФ")
payload = b"Hello, world!" * 7000
iso.add_fp(io.BytesIO(payload), len(payload), iso_path="/DIR/TEST.TXT;1", udf_path="/УДФ/тест.txt")
output = io.BytesIO()
iso.write_fp(output)
iso.close()
image = bytearray(output.getvalue())
# Keep LBAs intact, replacing the ISO bridge descriptors with UDF VRS.
assert image[18*2048+1:18*2048+6] == b"BEA01"
image[16*2048:19*2048] = image[18*2048:21*2048]
image[19*2048:21*2048] = bytes(4096)
Path(__file__).with_name("udf.iso.gz").write_bytes(gzip.compress(image, mtime=0))

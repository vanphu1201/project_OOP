"""Chạy demo trong thư mục tạm; không sửa main.cpp, CMake hay dữ liệu thật."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true', help='Chạy kịch bản kiểm tra tự động')
    parser.add_argument('--compiler', default='g++')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[2]
    seed_names = ('customers.txt', 'shipping_lines.txt', 'shipping_routes.txt',
                  'containers.txt', 'tariffs.txt', 'bookings.txt', 'shipments.txt',
                  'customer_operations.txt', 'debit_notes.txt')
    missing_seed = [name for name in seed_names
                    if not (root/'data/seed'/name).is_file()]
    if missing_seed:
        raise SystemExit('Thieu file data/seed: ' + ', '.join(missing_seed))
    original=(root/'src/main.cpp').read_text(encoding='utf-8-sig')
    hook='repository.loadAll();'
    if original.count(hook)!=1:
        raise SystemExit('main.cpp đã thay đổi, cần nhóm kiểm tra lại điểm nạp seed.')
    with tempfile.TemporaryDirectory(prefix='logistics_seed_') as td:
        work=Path(td)
        shutil.copytree(root/'data/seed', work/'data/seed')
        (work/'data/demo').mkdir()
        for path in (root/'data/demo').glob('*.csv'):
            shutil.copy2(path, work/'data/demo'/path.name)
        source=work/'SeedDemoMain.cpp'
        source.write_text('#include "SeedDemoLoader.h"\n'+original.replace(
            hook, hook+'\n        if (simulatedClockPtr != nullptr) logistics::seed_demo::load(repository, "data/seed");',1),
            encoding='utf-8')
        sources=[source]+sorted(p for p in (root/'src').rglob('*.cpp') if p!=root/'src/main.cpp')
        def compile_source(pair):
            i,path=pair
            obj=work/f'{i}.o'
            subprocess.run([args.compiler,'-std=c++17','-Wall','-Wextra','-I'+str(root/'include'),
                            '-I'+str(root/'data/demo'),'-c',str(path),'-o',str(obj)],check=True)
            return obj
        print('Dang bien dich demo rieng (khong sua repo)...',flush=True)
        with ThreadPoolExecutor(max_workers=min(6,os.cpu_count() or 2)) as pool:
            objects=list(pool.map(compile_source,enumerate(sources)))
        exe=work/('logistics_seed_demo.exe' if os.name=='nt' else 'logistics_seed_demo')
        subprocess.run([args.compiler,*map(str,objects),'-o',str(exe)],check=True)
        if args.check:
            script=(root/'data/demo/smoke_input.txt').read_text(encoding='utf-8')
            run=subprocess.run([str(exe)],cwd=work,input=script,text=True,encoding='utf-8',
                               errors='replace',stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=30)
            print(run.stdout)
            required=['SEED OK:', 'BKG-0004','BKG-0006','Doc: 4, hop le: 4, loi: 0, da nhap: 4',
                      'Doc: 3, hop le: 3, loi: 0, da nhap: 3','DRAFT008', 'Tong sau dieu ch : 2030000 VND', 'Thieu bieu phi   : 1',
                      'Tre toi da (gio): 10', 'Doc: 8, hop le: 2, loi: 6, da nhap: 0',
                      'Doc: 8, hop le: 1, loi: 7, da nhap: 0',
                      'HOAN TAC THANH CONG', 'Tong goc         : 2730000 VND']
            missing=[item for item in required if item not in run.stdout]
            if run.returncode or missing:
                raise SystemExit(f'Smoke FAIL: exit={run.returncode}, missing={missing}')
            print('Seed demo smoke PASS')
        else:
            print('Chon 2, Enter de dung ngay mo phong 20/12/2026 08:00. Du lieu chi o phien demo.',flush=True)
            subprocess.run([str(exe)],cwd=work,check=True)

if __name__=='__main__':
    main()

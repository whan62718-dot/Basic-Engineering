"""
export.py — YOLO 模型导出脚本（PT → ONNX）
============================================

将 YOLOv8 .pt 模型导出为 .onnx 格式，供推理和量化使用。

用法：
  python export.py --weights best.pt --img 640 --batch 1
"""

import sys
import argparse
import os

# ── 强制 UTF-8 ─────────────────────────────────────────────────
sys.stdout.reconfigure(encoding='utf-8', errors='replace')
sys.stderr.reconfigure(encoding='utf-8', errors='replace')


def parse_args():
    parser = argparse.ArgumentParser(description="YOLO 模型导出脚本")
    parser.add_argument("--weights",    type=str, required=True,
                       help="模型权重路径 (.pt)")
    parser.add_argument("--img",        type=int, default=640,
                       help="输入图像尺寸")
    parser.add_argument("--batch",      type=int, default=1,
                       help="批次大小")
    parser.add_argument("--opset",      type=int, default=12,
                       help="ONNX opset 版本")
    parser.add_argument("--simplify",   action="store_true",
                       help="简化 ONNX 模型")
    parser.add_argument("--dynamic",    action="store_true",
                       help="动态输入尺寸")
    parser.add_argument("--half",       action="store_true",
                       help="导出 FP16 半精度")
    parser.add_argument("--output",    type=str, default="",
                       help="输出路径 (默认同目录下)")
    return parser.parse_args()


def log(msg: str):
    print(f"[export] {msg}", flush=True)


def main():
    args = parse_args()
    
    if not os.path.exists(args.weights):
        print(f"错误: 模型文件不存在: {args.weights}", flush=True)
        return
    
    log(f"源模型: {args.weights}")
    log(f"输入尺寸: {args.img}x{args.img}")
    log(f"批次大小: {args.batch}")
    log(f"opset: {args.opset}")
    
    try:
        from ultralytics import YOLO
        
        log("加载模型...")
        model = YOLO(args.weights)
        
        # 导出参数
        export_args = {
            'format': 'onnx',
            'imgsz': args.img,
            'batch': args.batch,
            'opset': args.opset,
            'half': args.half,
            'verbose': True,
        }
        
        if args.dynamic:
            export_args['dynamic'] = True
        
        log("开始导出...")
        log("-" * 40)
        
        # 执行导出
        success = model.export(**export_args)
        
        log("-" * 40)
        log(f"导出成功!")
        log(f"ONNX 模型: {success}")
        
        # 如果需要简化
        if args.simplify:
            try:
                import onnxsim
                log("简化 ONNX 模型...")
                onnxsim.simplify(success)
                log("简化完成!")
            except ImportError:
                log("onnxsim 未安装，跳过简化 (pip install onnxsim)")
        
        log(f"=" * 40)
        log(f"导出完成!")
        log(f"模型路径: {success}")
        log(f"=" * 40)
        
    except Exception as e:
        import traceback
        log(f"导出失败: {e}")
        log(traceback.format_exc())


if __name__ == "__main__":
    main()

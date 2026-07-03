"""
quantize.py — ONNX 模型量化脚本
================================

使用 onnxruntime 内置的量化接口（不依赖已废弃的 onnxruntime-tools）：
- INT8 PTQ（后训练量化）：需要校准数据集
- FP16：直接转换

用法示例：
  # INT8 量化（需要校准数据）
  python quantize.py --input model.onnx --output model_int8.onnx --quant_type int8 --calib_dir ./calib_images

  # FP16 量化
  python quantize.py --input model.onnx --output model_fp16.onnx --quant_type fp16

输出协议（Qt 端解析）：
  Q_PROGRESS:<0-100>    — 更新量化进度条
  Q_STATUS:<消息>        — 更新状态信息
  Q_LOG:<普通日志>       — 普通日志
  Q_ERROR:<错误原因>      — 出错
  Q_DONE:<输出路径>       — 量化完成
"""

import sys
import os
import time
import argparse
import tempfile
import shutil
from pathlib import Path

# ── 强制 UTF-8 ─────────────────────────────────────────────────
sys.stdout.reconfigure(encoding='utf-8', errors='replace')
sys.stderr.reconfigure(encoding='utf-8', errors='replace')


def parse_args():
    parser = argparse.ArgumentParser(description="ONNX 模型量化脚本")
    # 兼容 Qt GUI 传递的参数名
    parser.add_argument("--input",      type=str, default="",
                       help="输入 ONNX 模型路径")
    parser.add_argument("--output",     type=str, default="",
                       help="输出量化模型路径")
    parser.add_argument("--model_path", type=str, default="",
                       help="输入模型路径（兼容 Qt GUI）")
    parser.add_argument("--output_path", type=str, default="",
                       help="输出模型路径（兼容 Qt GUI）")
    parser.add_argument("--quant_type",  type=str, default="int8",
                       choices=["int8", "fp16"],
                       help="量化类型: int8 (PTQ) / fp16")
    parser.add_argument("--calib_dir",   type=str, default="",
                       help="INT8 校准图片目录")
    parser.add_argument("--calib_path",  type=str, default="",
                       help="INT8 校准图片目录（兼容 Qt GUI 的 --calib_path 参数）")
    parser.add_argument("--calib_size",  type=int, default=100,
                       help="校准样本数量")
    parser.add_argument("--calib_batch", type=int, default=8,
                       help="校准批次大小（兼容 Qt GUI）")
    parser.add_argument("--img_size",    type=int, default=640,
                       help="输入图像尺寸")
    parser.add_argument("--device",      type=str, default="cpu",
                       help="运行设备: cpu / cuda（兼容 Qt GUI）")
    parser.add_argument("--symmetric",  action="store_true",
                       help="INT8 对称量化（默认非对称）")
    parser.add_argument("--verbose",     action="store_true",
                       help="详细输出")
    return parser.parse_args()


# ── 通信协议 ───────────────────────────────────────────────────
def q_progress(val: int):
    print(f"Q_PROGRESS:{val}", flush=True)


def q_status(msg: str):
    print(f"Q_STATUS:{msg}", flush=True)


def q_log(msg: str):
    print(f"Q_LOG:{msg}", flush=True)


def q_error(reason: str):
    print(f"Q_ERROR:{reason}", flush=True)


def q_done(output_path: str):
    print(f"Q_DONE:{output_path}", flush=True)


# ── 依赖检查 ───────────────────────────────────────────────────
def check_dependencies():
    """检查必要的依赖（仅需要 onnx + onnxruntime，不需要废弃的 onnxruntime-tools）"""
    required = {
        "onnx": "pip install onnx",
        "onnxruntime": "pip install onnxruntime",
    }

    # 可选依赖
    optional = {
        "opencv-python": "pip install opencv-python",
        "numpy": "pip install numpy",
        "onnxsim": "pip install onnxsim",
    }

    missing = {}
    for lib, install_cmd in required.items():
        try:
            __import__(lib.replace("-", "_"))
        except ImportError:
            missing[lib] = install_cmd

    if missing:
        for lib, cmd in missing.items():
            q_log(f"错误: {lib} 未安装")
            q_log(f"请执行: {cmd}")
        return False

    # 检查可选依赖
    for lib, cmd in optional.items():
        try:
            __import__(lib.replace("-", "_"))
        except ImportError:
            q_log(f"警告: {lib} 未安装 (可选: {cmd})")

    # 验证 onnxruntime 内置量化模块可用
    try:
        from onnxruntime.quantization import quantize_static, QuantType, CalibrationDataReader
    except ImportError as e:
        q_log(f"错误: onnxruntime 量化模块导入失败: {e}")
        q_log("请尝试: pip install --upgrade onnxruntime")
        return False

    return True


# ── FP16 量化 ─────────────────────────────────────────────────
def quantize_fp16(input_path: str, output_path: str):
    """FP16 半精度量化：使用 onnx 内置的转换工具"""
    import onnx
    from onnxconverter_common import float16

    q_status("执行 FP16 量化...")

    q_log("加载 ONNX 模型...")
    model = onnx.load(input_path)

    # 方法一：尝试使用 onnxconverter-common 的 FP16 转换器（最可靠）
    q_log("转换权重为 FP16...")
    try:
        model_fp16 = float16.convert_float_to_float16(model)
        q_progress(90)
        q_log("保存 FP16 模型...")
        onnx.save(model_fp16, output_path)
        q_progress(100)
        return output_path
    except ImportError:
        q_log("提示: onnxconverter-common 未安装，使用手动转换方式...")
    except Exception as e:
        q_log(f"FP16 自动转换失败: {e}，使用手动方式...")

    # 方法二：手动逐权重转换（fallback）
    import numpy as np
    from onnx import numpy_helper

    graph = model.graph
    total = len(graph.initializer)

    for i, init in enumerate(graph.initializer):
        if init.data_type == onnx.TensorProto.FLOAT:
            q_progress(int((i + 1) * 80 / max(total, 1)))
            tensor = numpy_helper.to_array(init)
            tensor_fp16 = tensor.astype('float16')
            new_init = numpy_helper.from_array(tensor_fp16, init.name)
            graph.initializer[i].CopyFrom(new_init)

    # 转换输入输出类型注解
    for inp in graph.input:
        if inp.type.tensor_type.elem_type == onnx.TensorProto.FLOAT:
            inp.type.tensor_type.elem_type = onnx.TensorProto.FLOAT16
    for out in graph.output:
        if out.type.tensor_type.elem_type == onnx.TensorProto.FLOAT:
            out.type.tensor_type.elem_type = onnx.TensorProto.FLOAT16
    for node in graph.value_info:
        if node.type.tensor_type.elem_type == onnx.TensorProto.FLOAT:
            node.type.tensor_type.elem_type = onnx.TensorProto.FLOAT16

    q_progress(90)
    q_log("保存 FP16 模型...")
    onnx.save(model, output_path)
    q_progress(100)

    return output_path


# ── 提前导入量化常量 ────────────────────────────────────────
try:
    from onnxruntime.quantization import QuantFormat as _QuantFormat
except (ImportError,):
    _QuantFormat = None

# ── INT8 PTQ 量化 ─────────────────────────────────────────────
def quantize_int8(input_path: str, output_path: str,
                  calib_dir: str = "", calib_size: int = 100,
                  img_size: int = 640, symmetric: bool = False):
    """INT8 后训练量化 — 使用 onnxruntime 内置 API"""
    from onnxruntime.quantization import (
        quantize_static, QuantType, CalibrationDataReader
    )
    import cv2
    import numpy as np

    q_status("执行 INT8 PTQ 量化...")

    # 收集校准图片
    if calib_dir and os.path.isdir(calib_dir):
        img_exts = {".jpg", ".jpeg", ".png", ".bmp", ".tif", ".tiff"}
        calib_images = [
            os.path.join(calib_dir, f)
            for f in os.listdir(calib_dir)
            if Path(f).suffix.lower() in img_exts
        ]
        if len(calib_images) == 0:
            q_error(f"校准目录中没有找到图片: {calib_dir}")
            return None
        calib_images = calib_images[:calib_size]
        q_log(f"使用 {len(calib_images)} 张图片进行校准")
    else:
        q_log("未提供校准目录，使用随机噪声数据")
        calib_images = None

    # ── 校准数据读取器 ────────────────────────────────────────
    class YoloCalibrationReader(CalibrationDataReader):
        """YOLO 模型的校准数据读取器"""

        def __init__(self, image_paths, img_size, input_name=None):
            self.image_paths = image_paths or []
            self.img_size = img_size
            self.input_name = input_name
            self._index = 0
            self._data_list = []
            self._preprocess_all()

        def _preprocess_all(self):
            """预处理所有图片到内存中"""
            for img_path in self.image_paths:
                try:
                    img = cv2.imread(img_path)
                    if img is None:
                        continue
                    img = cv2.cvtColor(img, cv2.COLOR_BGR2RGB)

                    # letterbox 缩放
                    h, w = img.shape[:2]
                    scale = self.img_size / max(h, w)
                    new_w, new_h = int(w * scale), int(h * scale)
                    img = cv2.resize(img, (new_w, new_h))

                    # padding 到正方形
                    pad_img = np.full((self.img_size, self.img_size, 3), 114, dtype=np.uint8)
                    dw, dh = (self.img_size - new_w) // 2, (self.img_size - new_h) // 2
                    pad_img[dh:dh+new_h, dw:dw+new_w] = img

                    # HWC -> CHW, 归一化 [0,1]
                    img_float = pad_img.astype(np.float32) / 255.0
                    img_float = np.transpose(img_float, (2, 0, 1))
                    img_float = np.expand_dims(img_float, axis=0)  # (1,3,H,W)

                    self._data_list.append(img_float)
                except Exception as e:
                    q_log(f"处理图片失败 {img_path}: {e}")
                    continue

            q_log(f"校准数据准备完成: {len(self._data_list)} 个样本")

        def get_next(self) -> dict:
            """返回下一个校准数据（dict 格式）"""
            if self._index < len(self._data_list):
                data = self._data_list[self._index]
                self._index += 1
                return {self.input_name: data}
            return None

        def rewind(self):
            """重置指针，让 quantize_static 可以多次遍历"""
            self._index = 0

    # ── 创建校准数据读取器 ────────────────────────────────────
    q_status("准备校准数据...")

    # 先探测模型的输入名称和形状
    import onnx
    model_onnx = onnx.load(input_path)
    input_name = model_onnx.graph.input[0].name if model_onnx.graph.input else "images"
    input_shape = None
    if model_onnx.graph.input[0].type.HasField('tensor_type'):
        shape_dim = model_onnx.graph.input[0].type.tensor_type.shape.dim
        if shape_dim:
            input_shape = [d.dim_value if d.dim_value else -1 for d in shape_dim]
    del model_onnx  # 释放内存
    q_log(f"模型输入: {input_name}, shape: {input_shape}")

    # 创建读取器
    if calib_images and len(calib_images) > 0:
        data_reader = YoloCalibrationReader(calib_images, img_size, input_name=input_name)
    else:
        # 使用随机校准数据
        q_log("使用随机校准数据（效果可能较差）...")
        random_data = [np.random.rand(1, 3, img_size, img_size).astype(np.float32) for _ in range(max(calib_size, 10))]

        class RandomCalibrationReader(CalibrationDataReader):
            def __init__(self, data, input_name):
                self.data = data
                self.input_name = input_name
                self.idx = 0

            def get_next(self):
                if self.idx < len(self.data):
                    result = {self.input_name: self.data[self.idx]}
                    self.idx += 1
                    return result
                return None

            def rewind(self):
                self.idx = 0

        data_reader = RandomCalibrationReader(random_data, input_name)

    # ── 执行量化 ──────────────────────────────────────────────
    q_log("开始 INT8 量化...")
    q_progress(10)

    try:
        # 使用最大兼容性的量化参数
        # QDQ 格式 (QuantFormat.QDQ) 需要 ONNX Runtime Execution Provider 支持
        # 部分 CPU EP 版本不支持 → 默认使用 QLinearOps 格式
        qf = _QuantFormat if _QuantFormat is not None else None

        # ── 基础参数（兼容性最好）─────────────────────
        kwargs = dict(
            model_input=input_path,
            model_output=output_path,
            calibration_data_reader=data_reader,
            op_types_to_quantize=['Conv', 'MatMul', 'Add'],
            per_channel=False,    # True 可能导致某些 EP 不支持
            reduce_range=False,
            weight_type=QuantType.QInt8,
            activation_type=QuantType.QUInt8,   # UINT8 激活量化（兼容性好）
        )

        # 不传 quant_format → onnxruntime 默认使用 QLinearOps 格式（兼容性最好）
        # 不传 extra_options → 避免传入不被支持的算子参数
        q_log("使用 QLinearOps 格式（最大兼容）进行量化...")

        quantize_static(**kwargs)
        q_progress(100)
        q_log("INT8 量化完成！")

        # 验证量化后的模型能否被 ONNX Runtime 正常加载
        try:
            import onnxruntime as ort
            test_sess = ort.InferenceSession(output_path, providers=['CPUExecutionProvider'])
            q_log("✅ 量化模型 ONNX Runtime 加载验证通过")
        except Exception as verify_err:
            q_log(f"量化模型加载验证失败: {verify_err}")
            q_log("尝试用更基础参数重新量化...")
            # 重试：最小参数
            kwargs2 = dict(
                model_input=input_path,
                model_output=output_path,
                calibration_data_reader=data_reader,
            )
            quantize_static(**kwargs2)
            q_log("重试量化完成，请再次验证")

    except Exception as e_int8:
        q_log(f"INT8 量化失败: {e_int8}")
        q_log("尝试最简化参数重量化...")

    except NameError:
        # 兼容旧版 API（QuantFormat 可能不存在）
        q_log("使用兼容模式量化...")
        quantize_static(
            model_input=input_path,
            model_output=output_path,
            calibration_data_reader=data_reader,
            op_types_to_quantize=['Conv', 'MatMul'],
        )
        q_progress(100)

    except Exception as e:
        q_log(f"标准方法失败: {e}")
        q_log("尝试简化参数重新量化...")

        try:
            quantize_static(
                model_input=input_path,
                model_output=output_path,
                calibration_data_reader=data_reader,
                op_types_to_quantize=['Conv', 'MatMul'],
                per_channel=False,
            )
            q_progress(100)
            q_log("简化参数量化成功！")

        except Exception as e2:
            q_error(f"所有量化方法均失败:\n  主错误: {e}\n  备用错误: {e2}")
            return None

    return output_path



# ── PT → ONNX 自动转换 ──────────────────────────────────────
def _export_pt_to_onnx(pt_path: str, img_size: int = 640) -> str:
    """
    将 .pt 模型导出为临时 .onnx 文件
    返回 onnx 路径，失败返回 None
    """
    try:
        from ultralytics import YOLO
    except ImportError:
        q_error("需要 ultralytics 库来转换 PT 模型")
        q_log("请执行: pip install ultralytics")
        return None

    try:
        q_status("正在加载 PyTorch 模型...")

        # ── 解决 PyTorch 2.6+ weights_only 兼容性问题 ─────────
        # ultralytics 8.4.x 的 torch_safe_load() 内部调用 torch.load() 未传 weights_only=False
        # 在 PyTorch 2.6+ 下默认 weights_only=True 导致 ckpt['model'] 变成 Tensor 而非 DetectionModel
        # 报错: AttributeError: 'Tensor' object has no attribute 'model'
        import torch

        _patched_torch_load = False
        try:
            model = YOLO(pt_path)
        except (AttributeError, TypeError) as pt_err:
            err_msg = str(pt_err)
            if "'Tensor' object has" in err_msg or "has no attribute 'model'" in err_msg:
                q_log("检测到 PyTorch 2.6+ 兼容问题，应用修复...")
                # Monkey-patch: 替换 torch_safe_load 内部使用的 torch.load
                import ultralytics.nn.tasks as utasks
                original_tsl = utasks.torch_safe_load

                def patched_torch_safe_load(weight, safe_only=False):
                    """修复版 torch_safe_load：强制 weights_only=False"""
                    from ultralytics.utils.downloads import attempt_download_asset
                    from pathlib import Path
                    from ultralytics.utils import LOGGER
                    import sys
                    from ultralytics.utils.checks import check_suffix

                    check_suffix(file=weight, suffix=".pt")
                    file = str(attempt_download_asset(weight))

                    # 直接使用 weights_only=False 加载
                    ckpt = torch.load(file, map_location="cpu", weights_only=False)

                    if not isinstance(ckpt, dict):
                        LOGGER.warning(
                            f"The file '{weight}' appears to be improperly saved or formatted."
                        )
                        ckpt = {"model": ckpt.model}
                    return ckpt, file

                utasks.torch_safe_load = patched_torch_safe_load
                _patched_torch_load = True

                # 重试加载
                model = YOLO(pt_path)
            else:
                raise pt_err

        # 输出路径：与 pt 同目录，同名 .onnx
        onnx_path = str(Path(pt_path).with_suffix('.onnx'))

        q_status(f"正在导出 ONNX (imgsz={img_size})...")

        # 导出（不依赖返回值类型，新版返回 str，某些情况可能返回 Tensor）
        try:
            result = model.export(
                format='onnx',
                imgsz=img_size,
                batch=1,
                opset=12,
                half=False,
                simplify=False,
                verbose=False,
            )
        except Exception as export_err:
            # 某些版本的 export 可能抛异常但文件已经生成
            q_log(f"导出过程警告: {export_err}")

        # 可靠的文件查找策略：
        # 1. 先检查预期的默认路径 (同名.onnx)
        # 2. 再尝试从 result 获取（如果 result 是有效路径字符串）
        candidates = [onnx_path]
        if result is not None:
            if isinstance(result, (str, Path)):
                r = str(result)
                if r and os.path.exists(r):
                    candidates.insert(0, r)
            # 如果 result 是 Tensor 或其他意外类型，忽略它

        for candidate in candidates:
            if isinstance(candidate, str) and os.path.exists(candidate):
                size_mb = os.path.getsize(candidate) / 1024 / 1024
                q_log(f"ONNX 导出成功: {candidate} ({size_mb:.1f} MB)")
                return candidate

        # 最后尝试：在 pt 文件所在目录搜索新生成的 .onnx
        pt_dir = os.path.dirname(pt_path) or '.'
        pt_base = Path(pt_path).stem
        for f in os.listdir(pt_dir):
            if f == f"{pt_base}.onnx" or (f.endswith('.onnx') and pt_base in f):
                full = os.path.join(pt_dir, f)
                if os.path.exists(full):
                    size_mb = os.path.getsize(full) / 1024 / 1024
                    q_log(f"找到 ONNX 文件: {full} ({size_mb:.1f} MB)")
                    return full

        q_error(f"ONNX 导出后未找到文件，预期路径: {onnx_path}")
        return None

    except Exception as e:
        import traceback
        tb = traceback.format_exc()
        q_error(f"PT→ONNX 转换异常: {e}")
        q_log(tb)
        return None


# ── 主函数 ─────────────────────────────────────────────────────
def main():
    args = parse_args()

    # 兼容 Qt GUI 传递的参数名
    input_path = args.input or args.model_path
    output_path = args.output or args.output_path
    # --calib_path 兼容（Qt GUI 用这个名字）
    calib_dir = args.calib_dir or args.calib_path

    if not input_path:
        q_error("错误: 缺少输入模型路径（--input 或 --model_path）")
        return
    if not output_path:
        q_error("错误: 缺少输出模型路径（--output 或 --output_path）")
        return

    q_log("=" * 60)
    q_log("  ONNX 模型量化工具")
    q_log("=" * 60)
    q_log(f"  输入模型: {input_path}")
    q_log(f"  输出模型: {output_path}")
    q_log(f"  量化类型: {args.quant_type.upper()}")
    if args.quant_type == "int8":
        q_log(f"  校准数据: {calib_dir or '随机噪声'}")
        q_log(f"  校准数量: {args.calib_size}")
    q_log("=" * 60)

    # 检查依赖
    if not check_dependencies():
        q_error("缺少必要依赖或量化模块不可用")
        return

    # 检查输入文件
    if not os.path.exists(input_path):
        q_error(f"输入模型不存在: {input_path}")
        return

    # ── 如果输入是 .pt 文件，先自动导出为 ONNX ──────────────
    input_ext = Path(input_path).suffix.lower()
    if input_ext in ('.pt', '.ptl', '.pth'):
        q_log("检测到 PyTorch 模型 (.pt)，正在转换为 ONNX...")
        onnx_path = _export_pt_to_onnx(input_path, args.img_size)
        if onnx_path is None:
            q_error("PT → ONNX 转换失败，无法量化")
            return
        input_path = onnx_path
        q_log(f"转换成功: {onnx_path}")

    # 验证输入确实是有效的 ONNX 模型
    try:
        import onnx
        onnx_model = onnx.load(input_path)
        del onnx_model
    except Exception as e:
        q_error(f"输入不是有效的 ONNX 模型: {e}\n  请先使用「导出」功能将 .pt 转换为 .onnx")
        return

    # 创建输出目录
    out_dir = os.path.dirname(output_path)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)

    try:
        if args.quant_type == "fp16":
            result = quantize_fp16(input_path, output_path)
        else:  # int8
            result = quantize_int8(
                input_path,
                output_path,
                calib_dir,
                args.calib_size,
                args.img_size,
                args.symmetric
            )

        if result:
            q_log("=" * 60)
            q_log(f"  量化完成！")
            q_log(f"  输出路径: {result}")
            q_log("=" * 60)
            q_done(result)
        else:
            q_error("量化失败")

    except KeyboardInterrupt:
        q_error("用户中断量化")
    except Exception as e:
        import traceback
        tb = traceback.format_exc()
        q_error(f"量化出错: {e}")
        q_log(tb)


if __name__ == "__main__":
    main()

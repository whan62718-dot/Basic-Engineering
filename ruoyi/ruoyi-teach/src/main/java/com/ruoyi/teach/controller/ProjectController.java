package com.ruoyi.teach.controller;

import com.ruoyi.common.core.controller.TeachBaseController;
import com.ruoyi.common.core.domain.AjaxResult;
import com.ruoyi.teach.domain.entity.TeachProjectInfo;
import com.ruoyi.teach.service.ITeachProjectInfoService;
import lombok.RequiredArgsConstructor;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import org.springframework.web.bind.annotation.RestController;

import java.util.List;

@RestController
@RequiredArgsConstructor
@RequestMapping("/ProjectInfo")
public class ProjectController extends TeachBaseController {

    private final ITeachProjectInfoService teachProjectInfoService;

    @GetMapping("/list")
    public AjaxResult list(
            @RequestParam(value = "PrjName", required = false) String prjName,
            @RequestParam(value = "PrjCode", required = false) String prjCode,
            @RequestParam(value = "PrjType", required = false) Long prjType,
            @RequestParam(value = "PrjStatus", required = false) String prjStatus,
            @RequestParam(value = "Manager", required = false) String manager,
            @RequestParam(value = "pageNum", required = false) Integer pageNum,
            @RequestParam(value = "pageSize", required = false) Integer pageSize
    ) {
        startPage(pageNum, pageSize);
        return getPagedData(
                teachProjectInfoService.findByConditions(prjName, prjCode, prjType, prjStatus, manager, pageNum, pageSize),
                pageNum == null ? 1 : pageNum,
                pageSize == null ? 10 : pageSize
        );
    }

    @GetMapping("/detail")
    public AjaxResult detail(@RequestParam("Id") Integer id) {
        return success(teachProjectInfoService.findById(id));
    }

    @PostMapping("/add")
    public AjaxResult add(@RequestBody TeachProjectInfo teachProjectInfo) {
        return toAjax(teachProjectInfoService.addProjectInfo(teachProjectInfo));
    }

    @PostMapping("/update")
    public AjaxResult update(@RequestBody TeachProjectInfo teachProjectInfo) {
        return toAjax(teachProjectInfoService.updateProjectInfo(teachProjectInfo));
    }

    @PostMapping("/delete")
    public AjaxResult delete(@RequestBody List<Integer> ids) {
        if (ids == null || ids.isEmpty()) {
            return error("删除失败，缺少项目ID");
        }
        return toAjax(teachProjectInfoService.deleteProjectInfo(ids));
    }

}

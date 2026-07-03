package com.ruoyi.teach.service;

import com.ruoyi.teach.domain.entity.TeachProjectInfo;

import java.util.List;

public interface ITeachProjectInfoService {

    List<TeachProjectInfo> findByConditions(
            String prjName,
            String prjCode,
            Long prjType,
            String prjStatus,
            String manager,
            Integer pageNum,
            Integer pageSize
    );

    TeachProjectInfo findById(Integer id);

    int addProjectInfo(TeachProjectInfo teachProjectInfo);

    int updateProjectInfo(TeachProjectInfo teachProjectInfo);

    int deleteProjectInfo(List<Integer> ids);

}

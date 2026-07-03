package com.ruoyi.teach.service.impl;

import com.ruoyi.teach.domain.entity.TeachProjectInfo;
import com.ruoyi.teach.mapper.TeachProjectInfoMapper;
import com.ruoyi.teach.service.ITeachProjectInfoService;
import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;

import java.util.List;

@Service
@RequiredArgsConstructor
public class TeachProjectInfoServiceImpl implements ITeachProjectInfoService {

    private final TeachProjectInfoMapper teachProjectInfoMapper;

    @Override
    public List<TeachProjectInfo> findByConditions(String prjName, String prjCode, Long prjType, String prjStatus, String manager, Integer pageNum, Integer pageSize) {
        return teachProjectInfoMapper.findByConditions(prjName, prjCode, prjType, prjStatus, manager, pageNum, pageSize);
    }

    @Override
    public TeachProjectInfo findById(Integer id) {
        return teachProjectInfoMapper.findById(id);
    }

    @Override
    public int addProjectInfo(TeachProjectInfo teachProjectInfo) {
        return teachProjectInfoMapper.addProjectInfo(teachProjectInfo);
    }

    @Override
    public int updateProjectInfo(TeachProjectInfo teachProjectInfo) {
        return teachProjectInfoMapper.updateProjectInfo(teachProjectInfo);
    }

    @Override
    public int deleteProjectInfo(List<Integer> ids) {
        return teachProjectInfoMapper.deleteProjectInfo(ids);
    }

}

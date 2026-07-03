package com.ruoyi.teach.mapper;

import com.ruoyi.teach.domain.entity.TeachProjectInfo;
import org.apache.ibatis.annotations.Mapper;
import org.apache.ibatis.annotations.Param;

import java.util.List;

@Mapper
public interface TeachProjectInfoMapper {

    List<TeachProjectInfo> findByConditions(
            @Param("prjName") String prjName,
            @Param("prjCode") String prjCode,
            @Param("prjType") Long prjType,
            @Param("prjStatus") String prjStatus,
            @Param("manager") String manager,
            @Param("pageNum") Integer pageNum,
            @Param("pageSize") Integer pageSize
    );

    TeachProjectInfo findById(@Param("id") Integer id);

    int addProjectInfo(TeachProjectInfo teachProjectInfo);

    int updateProjectInfo(TeachProjectInfo teachProjectInfo);

    int deleteProjectInfo(@Param("ids") List<Integer> ids);


}

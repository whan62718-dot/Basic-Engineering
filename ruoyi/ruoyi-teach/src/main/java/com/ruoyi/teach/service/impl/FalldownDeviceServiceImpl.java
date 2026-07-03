package com.ruoyi.teach.service.impl;

import com.ruoyi.teach.domain.entity.FalldownDevice;
import com.ruoyi.teach.mapper.FalldownDeviceMapper;
import com.ruoyi.teach.service.IFalldownDeviceService;
import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;

import java.util.List;

@Service
@RequiredArgsConstructor
public class FalldownDeviceServiceImpl implements IFalldownDeviceService {

    private final FalldownDeviceMapper falldownDeviceMapper;

    @Override
    public List<FalldownDevice> findByConditions(String deviceCode, String model, String status, Integer pageNum, Integer pageSize) {
        return falldownDeviceMapper.findByConditions(deviceCode, model, status, pageNum, pageSize);
    }

    @Override
    public FalldownDevice findById(Long id) {
        return falldownDeviceMapper.findById(id);
    }

    @Override
    public int addFalldownDevice(FalldownDevice falldownDevice) {
        return falldownDeviceMapper.addFalldownDevice(falldownDevice);
    }

    @Override
    public int updateFalldownDevice(FalldownDevice falldownDevice) {
        return falldownDeviceMapper.updateFalldownDevice(falldownDevice);
    }

    @Override
    public int deleteFalldownDevice(List<Long> ids) {
        return falldownDeviceMapper.deleteFalldownDevice(ids);
    }
}

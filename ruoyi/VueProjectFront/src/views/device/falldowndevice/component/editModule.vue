<template>
  <div class="system-menu-container">
    <el-dialog v-model="isShowDialog" width="769px">
      <template #title>
        <div style="font-size: large" v-drag="['.system-menu-container .el-dialog', '.system-menu-container .el-dialog__header']">{{ title }}</div>
      </template>
      <el-form
        ref="ruleFormRef"
        :model="ruleForm"
        :rules="ruleRules"
        size="small"
        label-width="100px"
      >
        <el-row :gutter="35">
          <el-col :span="24" class="mb20">
            <el-form-item label="Model" prop="Model">
              <el-input v-model="ruleForm.Model" placeholder="Enter model" />
            </el-form-item>
          </el-col>
          <el-col :span="24" class="mb20">
            <el-form-item label="Device Code" prop="DeviceCode">
              <el-input v-model="ruleForm.DeviceCode" placeholder="Enter device code" />
            </el-form-item>
          </el-col>
          <el-col :span="24" class="mb20">
            <el-form-item label="Contact Phones" prop="ContactPhones">
              <el-input v-model="ruleForm.ContactPhones" placeholder="Enter contact phones" />
            </el-form-item>
          </el-col>
          <el-col :span="24" class="mb20">
            <el-form-item label="Phone" prop="Phone">
              <el-input v-model="ruleForm.Phone" placeholder="Enter phone" />
            </el-form-item>
          </el-col>
          <el-col :span="24" class="mb20">
            <el-form-item label="Status" prop="Status">
              <el-radio-group v-model="ruleForm.Status">
                <el-radio
                  v-for="dict in statusOptions"
                  :key="dict.dictValue"
                  :label="dict.dictValue"
                >{{ dict.dictLabel }}</el-radio>
              </el-radio-group>
            </el-form-item>
          </el-col>
          <el-col :span="24" class="mb20">
            <el-form-item label="Remark" prop="Remark">
              <el-input v-model="ruleForm.Remark" type="textarea" placeholder="Enter remark" />
            </el-form-item>
          </el-col>
        </el-row>
      </el-form>
      <template #footer>
        <span class="dialog-footer">
          <el-button @click="onCancel" size="small">Cancel</el-button>
          <el-button type="primary" @click="onSubmit" size="small">Confirm</el-button>
        </span>
      </template>
    </el-dialog>
  </div>
</template>

<script lang="ts">
import { reactive, toRefs, ref, unref, getCurrentInstance } from "vue";
import { updateFalldownDevice, addFalldownDevice } from "/@/api/device/falldowndevice";
import { ElMessage } from "element-plus";

export default {
  name: "editFalldownDevice",
  props: {
    title: {
      type: String,
      default: () => "",
    },
  },
  setup() {
    const { proxy } = getCurrentInstance() as any;
    const ruleFormRef = ref<HTMLElement | null>(null);
    const state = reactive({
      isShowDialog: false,
      ruleForm: {
        Id: 0,
        DeviceCode: "",
        Model: "",
        ContactPhones: "",
        Phone: "",
        Status: "0",
        Remark: "",
      },
      statusOptions: [] as any[],
      ruleRules: {
        DeviceCode: [{ required: true, message: "Device code is required", trigger: "blur" }],
        Model: [{ required: true, message: "Model is required", trigger: "blur" }],
      },
    });

    const openDialog = (row: any) => {
      if (row && row.Id) {
        state.ruleForm.Id = row.Id;
        state.ruleForm.DeviceCode = row.DeviceCode || "";
        state.ruleForm.Model = row.Model || "";
        state.ruleForm.ContactPhones = row.ContactPhones || "";
        state.ruleForm.Phone = row.Phone || "";
        state.ruleForm.Status = row.Status || "0";
        state.ruleForm.Remark = row.Remark || "";
      } else {
        initForm();
      }
      state.isShowDialog = true;
      proxy.getDicts("sys_normal_disable").then((response: any) => {
        state.statusOptions = response.data;
      });
    };

    const closeDialog = (row?: object) => {
      proxy.mittBus.emit("onEditPostModule", row);
      state.isShowDialog = false;
    };

    const onCancel = () => {
      closeDialog();
    };

    const onSubmit = () => {
      const formWrap = unref(ruleFormRef) as any;
      if (!formWrap) return;
      formWrap.validate((valid: boolean) => {
        if (!valid) return;
        const request = state.ruleForm.Id ? updateFalldownDevice(state.ruleForm) : addFalldownDevice(state.ruleForm);
        request.then(() => {
          ElMessage.success(state.ruleForm.Id ? "Updated successfully" : "Created successfully");
          closeDialog(state.ruleForm);
        });
      });
    };

    const initForm = () => {
      state.ruleForm.Id = 0;
      state.ruleForm.DeviceCode = "";
      state.ruleForm.Model = "";
      state.ruleForm.ContactPhones = "";
      state.ruleForm.Phone = "";
      state.ruleForm.Status = "0";
      state.ruleForm.Remark = "";
    };

    return {
      ruleFormRef,
      openDialog,
      closeDialog,
      onCancel,
      initForm,
      onSubmit,
      ...toRefs(state),
    };
  },
};
</script>
